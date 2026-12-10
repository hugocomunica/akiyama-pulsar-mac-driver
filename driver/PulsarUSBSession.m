#import "PulsarUSBSession.h"
#import <errno.h>
#import <stdlib.h>
#import <string.h>

static BOOL setEndpointSampleRate(IOUSBHostInterface *interface,
                                 UInt8 endpointAddress,
                                 NSError **error) {
    const UInt8 sampleRate24Bit[3] = { 0x80, 0xbb, 0x00 }; // 48,000 Hz
    NSMutableData *payload = [NSMutableData dataWithBytes:sampleRate24Bit
                                                   length:sizeof(sampleRate24Bit)];
    IOUSBDeviceRequest request = {0};
    request.bmRequestType = 0x22; // host-to-device, class, endpoint recipient
    request.bRequest = 0x01;      // UAC1 SET_CUR
    request.wValue = CFSwapInt16HostToLittle(0x0100); // sampling-frequency control
    request.wIndex = CFSwapInt16HostToLittle(endpointAddress);
    request.wLength = CFSwapInt16HostToLittle((UInt16)sizeof(sampleRate24Bit));
    return [interface sendDeviceRequest:request data:payload bytesTransferred:nil
                      completionTimeout:1.0 error:error];
}

static const int kPulsarVendorID = 0x200c;
static const int kPulsarProductID = 0x1033;
static const NSUInteger kPulsarPlaybackInterface = 1;
static const NSUInteger kPulsarCaptureInterface = 2;
static const NSUInteger kPulsarStreamingAlternateSetting = 1;
static const NSUInteger kPulsarPlaybackEndpoint = 0x01;
static const NSUInteger kPulsarCaptureEndpoint = 0x82;
static const UInt32 kFramesPerUSBTransfer = 8;
static const UInt32 kBytesPerUSBFrame = 384;
static const UInt32 kTransferSlotCount = 3;
static const UInt32 kPlaybackSchedulingLeadFrames = 32;
static const UInt32 kCaptureSchedulingLeadFrames = 32;
static const UInt32 kMinimumSchedulingLeadFrames = 16;

@interface PulsarUSBTransferSlot : NSObject
@property(nonatomic, strong) NSMutableData *data;
@property(nonatomic, assign) IOUSBHostIsochronousTransaction *transactions;
@end

@implementation PulsarUSBTransferSlot
- (instancetype)init {
    self = [super init];
    if (!self) return nil;
    _data = [NSMutableData dataWithLength:(size_t)kFramesPerUSBTransfer * kBytesPerUSBFrame];
    _transactions = calloc(kFramesPerUSBTransfer, sizeof(IOUSBHostIsochronousTransaction));
    if (!_data || !_transactions) return nil;
    for (UInt32 i = 0; i < kFramesPerUSBTransfer; i++) {
        _transactions[i].requestCount = kBytesPerUSBFrame;
        _transactions[i].offset = i * kBytesPerUSBFrame;
        _transactions[i].options = IOUSBHostIsochronousTransactionOptionsNone;
    }
    return self;
}
- (void)dealloc { free(_transactions); }
@end

@interface PulsarUSBSession ()
@property(nonatomic, strong, readwrite, nullable) IOUSBHostPipe *playbackPipe;
@property(nonatomic, strong, readwrite, nullable) IOUSBHostPipe *capturePipe;
@property(nonatomic, strong, nullable) IOUSBHostInterface *playbackInterface;
@property(nonatomic, strong, nullable) IOUSBHostInterface *captureInterface;
@property(nonatomic, strong) dispatch_queue_t queue;
@property(nonatomic, strong) NSMutableArray<PulsarUSBTransferSlot *> *playbackSlots;
@property(nonatomic, strong) NSMutableArray<PulsarUSBTransferSlot *> *captureSlots;
@property(nonatomic, assign, nullable) PulsarAudioRing *audioRing;
@property(nonatomic, copy) void (^playbackProvider)(void *bytes, size_t byteCount);
@property(nonatomic, copy) void (^captureConsumer)(const void *bytes, size_t byteCount);
@property(nonatomic, assign) uint64_t nextPlaybackFrame;
@property(nonatomic, assign) uint64_t nextCaptureFrame;
@property(nonatomic, assign, getter=isRunning) BOOL running;
@property(nonatomic, assign, getter=isClosed) BOOL closed;
@property(nonatomic, assign) NSUInteger playbackQueued;
@property(nonatomic, assign) NSUInteger captureQueued;
@property(nonatomic, assign) NSUInteger playbackCompleted;
@property(nonatomic, assign) NSUInteger captureCompleted;
@property(nonatomic, assign) NSUInteger playbackFailed;
@property(nonatomic, assign) NSUInteger captureFailed;
- (void)enqueueSlot:(PulsarUSBTransferSlot *)slot playback:(BOOL)playback;
- (void)enqueueSlot:(PulsarUSBTransferSlot *)slot playback:(BOOL)playback retrying:(BOOL)retrying;
@end

@implementation PulsarUSBSession

- (instancetype)initWithError:(NSError **)error {
    self = [super init];
    if (!self) return nil;

    _queue = dispatch_queue_create("local.pulsardriver.usb-audio", DISPATCH_QUEUE_SERIAL);
    _playbackSlots = [NSMutableArray array];
    _captureSlots = [NSMutableArray array];
    _playbackInterface = [self openInterface:kPulsarPlaybackInterface error:error];
    if (!_playbackInterface) return nil;

    _captureInterface = [self openInterface:kPulsarCaptureInterface error:error];
    if (!_captureInterface) {
        [self close];
        return nil;
    }

    _playbackPipe = [_playbackInterface copyPipeWithAddress:kPulsarPlaybackEndpoint error:error];
    if (!_playbackPipe) {
        [self close];
        return nil;
    }

    _capturePipe = [_captureInterface copyPipeWithAddress:kPulsarCaptureEndpoint error:error];
    if (!_capturePipe) {
        [self close];
        return nil;
    }
    return self;
}

- (BOOL)startWithPlaybackProvider:(void (^)(void *, size_t))playbackProvider
                   captureConsumer:(void (^)(const void *, size_t))captureConsumer
                             error:(NSError **)error {
    if (self.closed || !playbackProvider || !captureConsumer || !self.playbackPipe || !self.capturePipe) {
        if (error) *error = [NSError errorWithDomain:NSPOSIXErrorDomain code:EINVAL
                                            userInfo:@{NSLocalizedDescriptionKey:
                                                @"PULSAR USB session is not ready for streaming"}];
        return NO;
    }

    NSMutableArray<PulsarUSBTransferSlot *> *playbackSlots = [NSMutableArray array];
    NSMutableArray<PulsarUSBTransferSlot *> *captureSlots = [NSMutableArray array];
    for (UInt32 i = 0; i < kTransferSlotCount; i++) {
        PulsarUSBTransferSlot *playbackSlot = [[PulsarUSBTransferSlot alloc] init];
        PulsarUSBTransferSlot *captureSlot = [[PulsarUSBTransferSlot alloc] init];
        if (!playbackSlot || !captureSlot) {
            if (error) *error = [NSError errorWithDomain:NSPOSIXErrorDomain code:ENOMEM
                                                userInfo:@{NSLocalizedDescriptionKey:
                                                    @"Could not allocate PULSAR USB transfer buffers"}];
            return NO;
        }
        [playbackSlots addObject:playbackSlot];
        [captureSlots addObject:captureSlot];
    }

    dispatch_sync(self.queue, ^{
        if (self.running) return;
        self.playbackProvider = playbackProvider;
        self.captureConsumer = captureConsumer;
        self.playbackSlots = playbackSlots;
        self.captureSlots = captureSlots;
        self.running = YES;
        uint64_t currentFrame = [self.playbackInterface frameNumberWithTime:nil];
        // Leave enough USB frames to enqueue every initial playback/capture
        // slot before its first frame becomes too old for the controller.
        self.nextPlaybackFrame = currentFrame + kPlaybackSchedulingLeadFrames;
        self.nextCaptureFrame = currentFrame + kCaptureSchedulingLeadFrames;

        for (UInt32 i = 0; i < kTransferSlotCount; i++) {
            [self enqueueSlot:self.playbackSlots[i] playback:YES];
            [self enqueueSlot:self.captureSlots[i] playback:NO];
        }
    });
    // Read the result on the queue where `running` is owned. A request may
    // have been rejected while the initial transfer slots were being queued.
    __block BOOL started = NO;
    dispatch_sync(self.queue, ^{
        started = self.running;
    });
    return started;
}

- (BOOL)startWithAudioRing:(PulsarAudioRing *)ring error:(NSError **)error {
    if (!ring) {
        if (error) *error = [NSError errorWithDomain:NSPOSIXErrorDomain code:EINVAL
                                            userInfo:@{NSLocalizedDescriptionKey:
                                                @"PULSAR audio ring is required"}];
        return NO;
    }
    self.audioRing = ring;
    return [self startWithPlaybackProvider:^(void *bytes, size_t byteCount) {
        PulsarAudioRingReadPlaybackInt16Adaptive(ring, (int16_t *)bytes,
                                                byteCount / (4 * sizeof(int16_t)));
    } captureConsumer:^(const void *bytes, size_t byteCount) {
        PulsarAudioRingWriteCaptureInt16(ring, (const int16_t *)bytes,
                                         byteCount / (4 * sizeof(int16_t)));
    } error:error];
}

- (void)enqueueSlot:(PulsarUSBTransferSlot *)slot playback:(BOOL)playback {
    [self enqueueSlot:slot playback:playback retrying:NO];
}

- (void)enqueueSlot:(PulsarUSBTransferSlot *)slot playback:(BOOL)playback retrying:(BOOL)retrying {
    if (!self.running) return;

    IOUSBHostPipe *pipe = playback ? self.playbackPipe : self.capturePipe;
    uint64_t *nextFrame = playback ? &_nextPlaybackFrame : &_nextCaptureFrame;
    IOUSBHostInterface *interface = playback ? self.playbackInterface : self.captureInterface;
    if (playback) {
        self.playbackProvider(slot.data.mutableBytes, slot.data.length);
    } else {
        memset(slot.data.mutableBytes, 0, slot.data.length);
    }

    // IOUSBHost writes completion fields into this list. Restore each
    // transaction's input fields before reusing the slot for another request.
    for (UInt32 i = 0; i < kFramesPerUSBTransfer; i++) {
        IOUSBHostIsochronousTransaction *transaction = &slot.transactions[i];
        transaction->status = kIOReturnInvalid;
        transaction->requestCount = kBytesPerUSBFrame;
        transaction->offset = i * kBytesPerUSBFrame;
        transaction->completeCount = 0;
        transaction->timeStamp = 0;
        transaction->options = IOUSBHostIsochronousTransactionOptionsNone;
    }

    uint64_t currentFrame = [interface frameNumberWithTime:nil];
    UInt32 schedulingLead = playback
        ? kPlaybackSchedulingLeadFrames : kCaptureSchedulingLeadFrames;
    if (*nextFrame < currentFrame + kMinimumSchedulingLeadFrames) {
        *nextFrame = currentFrame + schedulingLead;
    }
    uint64_t firstFrame = *nextFrame;
    *nextFrame += kFramesPerUSBTransfer;

    NSError *error = nil;
    BOOL accepted = [pipe enqueueIORequestWithData:slot.data
                                   transactionList:slot.transactions
                              transactionListCount:kFramesPerUSBTransfer
                                  firstFrameNumber:firstFrame
                                           options:IOUSBHostIsochronousTransferOptionsNone
                                             error:&error
                                 completionHandler:^(IOReturn status,
                                     IOUSBHostIsochronousTransaction transactions[_Nonnull]) {
        if (!self.running) return;
        BOOL packetsSucceeded = (status == kIOReturnSuccess);
        UInt32 firstFailedIndex = kFramesPerUSBTransfer;
        for (UInt32 i = 0; i < kFramesPerUSBTransfer; i++) {
            IOUSBHostIsochronousTransaction *transaction = &transactions[i];
            if (transaction->status != kIOReturnSuccess ||
                transaction->completeCount != transaction->requestCount) {
                packetsSucceeded = NO;
                if (firstFailedIndex == kFramesPerUSBTransfer) firstFailedIndex = i;
                if (!playback) {
                    memset((UInt8 *)slot.data.mutableBytes + transaction->offset, 0,
                           transaction->requestCount);
                }
            }
        }
        if (packetsSucceeded) {
            if (playback) {
                self.playbackCompleted++;
                if (self.playbackCompleted % 100 == 0) {
                    PulsarAudioRingPlaybackStats stats = {0};
                    PulsarAudioRingGetPlaybackStats(self.audioRing, &stats);
                    NSLog(@"PULSAR playback transfers completed=%lu failed=%lu; HAL dropped=%llu frames, USB underrun=%llu frames, queued=%u frames, resample=%.6f",
                          (unsigned long)self.playbackCompleted,
                          (unsigned long)self.playbackFailed,
                          (unsigned long long)stats.halDroppedFrames,
                          (unsigned long long)stats.usbUnderrunFrames,
                          (unsigned)stats.queuedFrames,
                          stats.playbackSourceFramesPerOutputFrame);
                }
            } else {
                self.captureCompleted++;
                if (self.captureCompleted % 100 == 0) {
                    NSLog(@"PULSAR capture USB transfers completed=%lu failed=%lu",
                          (unsigned long)self.captureCompleted,
                          (unsigned long)self.captureFailed);
                }
            }
        } else {
            if (playback) self.playbackFailed++;
            else self.captureFailed++;
        }
        if (!playback && !self.closed) {
            self.captureConsumer(slot.data.bytes, slot.data.length);
        }
        if (!packetsSucceeded) {
            IOUSBHostIsochronousTransaction *transaction =
                firstFailedIndex < kFramesPerUSBTransfer
                    ? &transactions[firstFailedIndex] : NULL;
            NSLog(@"PULSAR %@ USB transfer failed: aggregate=0x%x frame=%llu txn=%u status=0x%x bytes=%u/%u",
                  playback ? @"playback" : @"capture", status,
                  (unsigned long long)firstFrame, firstFailedIndex,
                  transaction ? transaction->status : status,
                  transaction ? transaction->completeCount : 0,
                  transaction ? transaction->requestCount : 0);
        }
        [self enqueueSlot:slot playback:playback];
    }];
    if (!accepted) {
        if (!retrying && error.code == kIOReturnIsoTooOld) {
            uint64_t retryFrame = [interface frameNumberWithTime:nil] + schedulingLead;
            *nextFrame = retryFrame;
            NSLog(@"PULSAR %@ USB frame was too old; rescheduling once at frame %llu",
                  playback ? @"playback" : @"capture", (unsigned long long)retryFrame);
            [self enqueueSlot:slot playback:playback retrying:YES];
            return;
        }
        NSLog(@"PULSAR %@ USB transfer could not be queued: %@",
              playback ? @"playback" : @"capture", error);
        self.running = NO;
    } else if (playback) {
        self.playbackQueued++;
    } else {
        self.captureQueued++;
    }
}

- (void)stop {
    dispatch_sync(self.queue, ^{
        self.running = NO;
    });

    // Abort outside the completion queue: synchronous abort waits for the
    // outstanding callbacks, which are delivered on that queue.
    NSError *ignored = nil;
    [self.playbackPipe abortWithOption:IOUSBHostAbortOptionSynchronous error:&ignored];
    ignored = nil;
    [self.capturePipe abortWithOption:IOUSBHostAbortOptionSynchronous error:&ignored];

    dispatch_sync(self.queue, ^{
        [self.playbackSlots removeAllObjects];
        [self.captureSlots removeAllObjects];
        self.playbackProvider = nil;
        self.captureConsumer = nil;
        self.audioRing = NULL;
    });
}

- (io_service_t)findInterface:(NSUInteger)interfaceNumber {
    CFMutableDictionaryRef matching = IOServiceMatching(kIOUSBHostInterfaceClassName);
    if (!matching) return IO_OBJECT_NULL;

    io_iterator_t iterator = IO_OBJECT_NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iterator) != KERN_SUCCESS) {
        return IO_OBJECT_NULL;
    }

    io_service_t match = IO_OBJECT_NULL;
    io_service_t service = IO_OBJECT_NULL;
    while ((service = IOIteratorNext(iterator)) != IO_OBJECT_NULL) {
        int vendor = -1, product = -1, number = -1;
        CFTypeRef vendorRef = IORegistryEntryCreateCFProperty(service, CFSTR("idVendor"),
                                                               kCFAllocatorDefault, 0);
        CFTypeRef productRef = IORegistryEntryCreateCFProperty(service, CFSTR("idProduct"),
                                                                kCFAllocatorDefault, 0);
        CFTypeRef numberRef = IORegistryEntryCreateCFProperty(service, CFSTR("bInterfaceNumber"),
                                                               kCFAllocatorDefault, 0);
        if (vendorRef && CFGetTypeID(vendorRef) == CFNumberGetTypeID())
            CFNumberGetValue((CFNumberRef)vendorRef, kCFNumberIntType, &vendor);
        if (productRef && CFGetTypeID(productRef) == CFNumberGetTypeID())
            CFNumberGetValue((CFNumberRef)productRef, kCFNumberIntType, &product);
        if (numberRef && CFGetTypeID(numberRef) == CFNumberGetTypeID())
            CFNumberGetValue((CFNumberRef)numberRef, kCFNumberIntType, &number);
        if (vendorRef) CFRelease(vendorRef);
        if (productRef) CFRelease(productRef);
        if (numberRef) CFRelease(numberRef);

        if (vendor == kPulsarVendorID && product == kPulsarProductID &&
            number == (int)interfaceNumber) {
            match = service; // retain the iterator's reference for the caller
            break;
        }
        IOObjectRelease(service);
    }
    IOObjectRelease(iterator);
    return match;
}

- (IOUSBHostInterface *)openInterface:(NSUInteger)interfaceNumber error:(NSError **)error {
    io_service_t service = [self findInterface:interfaceNumber];
    if (service == IO_OBJECT_NULL) {
        if (error) *error = [NSError errorWithDomain:NSPOSIXErrorDomain
                                                code:ENODEV
                                            userInfo:@{NSLocalizedDescriptionKey:
                                                [NSString stringWithFormat:@"PULSAR USB interface %lu was not found",
                                                   (unsigned long)interfaceNumber]}];
        return nil;
    }

    IOUSBHostInterface *interface = [[IOUSBHostInterface alloc]
        initWithIOService:service
                  options:IOUSBHostObjectInitOptionsDeviceSeize
                    queue:self.queue
                   error:error
         interestHandler:nil];
    IOObjectRelease(service);
    if (!interface) return nil;

    if (![interface selectAlternateSetting:kPulsarStreamingAlternateSetting error:error]) {
        [interface destroy];
        return nil;
    }
    UInt8 endpointAddress = (interfaceNumber == kPulsarPlaybackInterface)
        ? (UInt8)kPulsarPlaybackEndpoint : (UInt8)kPulsarCaptureEndpoint;
    if (!setEndpointSampleRate(interface, endpointAddress, error)) {
        [interface selectAlternateSetting:0 error:nil];
        [interface destroy];
        return nil;
    }
    return interface;
}

- (void)close {
    if (self.closed) return;
    self.closed = YES;
    [self stop];
    NSLog(@"PULSAR USB statistics: playback queued=%lu completed=%lu failed=%lu; capture queued=%lu completed=%lu failed=%lu",
          (unsigned long)self.playbackQueued,
          (unsigned long)self.playbackCompleted,
          (unsigned long)self.playbackFailed,
          (unsigned long)self.captureQueued,
          (unsigned long)self.captureCompleted,
          (unsigned long)self.captureFailed);
    // Selecting alternate setting 0 relinquishes the isochronous bandwidth.
    NSError *ignored = nil;
    self.playbackPipe = nil;
    self.capturePipe = nil;
    [self.playbackInterface selectAlternateSetting:0 error:&ignored];
    ignored = nil;
    [self.captureInterface selectAlternateSetting:0 error:&ignored];

    [self.playbackInterface destroy];
    [self.captureInterface destroy];
    self.playbackPipe = nil;
    self.capturePipe = nil;
    self.playbackInterface = nil;
    self.captureInterface = nil;
}

- (void)dealloc {
    if (!self.closed) [self close];
}

@end
