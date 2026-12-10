#import <Foundation/Foundation.h>
#import <IOUSBHost/IOUSBHost.h>
#import "PulsarAudioRing.h"

NS_ASSUME_NONNULL_BEGIN

/// Opens and streams the Pulsar UAC1 interfaces for an AudioServerPlugIn.
/// Opening the interfaces seizes them from Apple's class drivers. Construct this
/// only when audio I/O starts, and close it promptly when I/O stops.
@interface PulsarUSBSession : NSObject

@property(nonatomic, strong, readonly, nullable) IOUSBHostPipe *playbackPipe;
@property(nonatomic, strong, readonly, nullable) IOUSBHostPipe *capturePipe;

- (nullable instancetype)initWithError:(NSError * _Nullable *)error;
- (BOOL)startWithPlaybackProvider:(void (^)(void *bytes, size_t byteCount))playbackProvider
                   captureConsumer:(void (^)(const void *bytes, size_t byteCount))captureConsumer
                             error:(NSError * _Nullable *)error;
- (BOOL)startWithAudioRing:(PulsarAudioRing *)ring error:(NSError * _Nullable *)error;
- (void)stop;
- (void)close;

@end

NS_ASSUME_NONNULL_END
