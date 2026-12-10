#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOKit/usb/IOUSBHostFamilyDefinitions.h>
#import <IOUSBHost/IOUSBHost.h>

#include <stdint.h>
#include <stdio.h>

// CAUTION: IOUSBHostInterface initialization establishes exclusive ownership
// of the matched interface. Do not run this probe while preserving normal
// MIDI/audio service is important; only use it after the user approves a
// temporary interface disconnect.

static BOOL IsPulsarAudioControlInterface(io_service_t service) {
    CFTypeRef product = IORegistryEntryCreateCFProperty(
        service, CFSTR("USB Product Name"), kCFAllocatorDefault, 0);
    CFTypeRef vendorID = IORegistryEntryCreateCFProperty(
        service, CFSTR("idVendor"), kCFAllocatorDefault, 0);
    CFTypeRef productID = IORegistryEntryCreateCFProperty(
        service, CFSTR("idProduct"), kCFAllocatorDefault, 0);
    CFTypeRef interfaceNumber = IORegistryEntryCreateCFProperty(
        service, CFSTR("bInterfaceNumber"), kCFAllocatorDefault, 0);

    BOOL matches = NO;
    if (product && CFGetTypeID(product) == CFStringGetTypeID() &&
        vendorID && CFGetTypeID(vendorID) == CFNumberGetTypeID() &&
        productID && CFGetTypeID(productID) == CFNumberGetTypeID() &&
        interfaceNumber && CFGetTypeID(interfaceNumber) == CFNumberGetTypeID()) {
        int vendor = 0, productNumber = 0, interface = -1;
        CFNumberGetValue((CFNumberRef)vendorID, kCFNumberIntType, &vendor);
        CFNumberGetValue((CFNumberRef)productID, kCFNumberIntType, &productNumber);
        CFNumberGetValue((CFNumberRef)interfaceNumber, kCFNumberIntType, &interface);
        matches = CFStringCompare((CFStringRef)product, CFSTR("PULSAR"), 0) ==
                      kCFCompareEqualTo &&
                  vendor == 0x200c && productNumber == 0x1033 && interface == 0;
    }

    if (product) CFRelease(product);
    if (vendorID) CFRelease(vendorID);
    if (productID) CFRelease(productID);
    if (interfaceNumber) CFRelease(interfaceNumber);
    return matches;
}

int main(void) {
    @autoreleasepool {
        CFMutableDictionaryRef matching = IOServiceMatching(kIOUSBHostInterfaceClassName);
        if (!matching) {
            fprintf(stderr, "Could not create USB interface match dictionary.\n");
            return 1;
        }

        io_iterator_t iterator = IO_OBJECT_NULL;
        kern_return_t result = IOServiceGetMatchingServices(
            kIOMainPortDefault, matching, &iterator);
        if (result != KERN_SUCCESS) {
            fprintf(stderr, "USB interface enumeration failed: 0x%x\n", result);
            return 1;
        }

        unsigned found = 0;
        io_service_t service;
        while ((service = IOIteratorNext(iterator)) != IO_OBJECT_NULL) {
            if (!IsPulsarAudioControlInterface(service)) {
                IOObjectRelease(service);
                continue;
            }

            found++;
            NSError *error = nil;
            IOUSBHostInterface *interface = [[IOUSBHostInterface alloc]
                initWithIOService:service
                          options:IOUSBHostObjectInitOptionsDeviceSeize
                            queue:nil
                           error:&error
                 interestHandler:nil];

            if (!interface) {
                fprintf(stderr, "PULSAR interface %u: cannot create exclusive IOUSBHost user client: %s (domain=%s, code=%ld)\n",
                        found,
                        error.localizedDescription.UTF8String ?: "unknown error",
                        error.domain.UTF8String ?: "unknown",
                        (long)error.code);
                IOObjectRelease(service);
                continue;
            }

            const IOUSBConfigurationDescriptor *configuration =
                interface.configurationDescriptor;
            if (!configuration) {
                fprintf(stderr, "PULSAR interface %u: configuration descriptor unavailable.\n", found);
                IOObjectRelease(service);
                continue;
            }

            const uint8_t *bytes = (const uint8_t *)configuration;
            size_t totalLength = configuration->wTotalLength;
            printf("PULSAR interface service %u: config length=%zu, interfaces=%u\n",
                   found, totalLength, configuration->bNumInterfaces);

            size_t offset = 0;
            while (offset + 2 <= totalLength) {
                uint8_t length = bytes[offset];
                uint8_t type = bytes[offset + 1];
                if (length < 2 || offset + length > totalLength) {
                    fprintf(stderr, "  Invalid descriptor boundary at offset %zu.\n", offset);
                    break;
                }

                printf("  offset=%03zu type=0x%02x length=%u bytes=", offset, type, length);
                for (uint8_t i = 0; i < length; i++) {
                    printf("%02x", bytes[offset + i]);
                    if (i + 1 < length) putchar(' ');
                }
                putchar('\n');
                offset += length;
            }

            [interface destroy];
            IOObjectRelease(service);
        }

        IOObjectRelease(iterator);
        if (found == 0) {
            fprintf(stderr, "No matching PULSAR USB audio interfaces found.\n");
            return 2;
        }
    }
    return 0;
}
