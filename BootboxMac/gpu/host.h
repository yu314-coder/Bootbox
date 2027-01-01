/* host.h - the Mac side of the GPU line: takes the guest programs' connections, draws, shows. SPDX-License-Identifier: MIT */
#import <AppKit/AppKit.h>

/// Lies over the virtual machine's view and shows what the GPU drew: windows of Linux programs where their windows are, or
/// Android's whole screen. Mouse and keyboard go to the view underneath.
@interface GpuView : NSView
@property (nonatomic, readonly) uint64_t frames;      // shown since the start
@property (nonatomic, readonly) NSSize screenSize;    // pixels of Android's last frame, zero before it
@property (nonatomic) int turn;                       // Android's rotation in quarter turns to the left
@property (nonatomic, copy, nullable) void (^onScreenSize)(NSSize);
@end

/// Starts the renderer (once per run of the app). NO = the Mac offers no OpenGL 4.1: programs in the guest draw in software.
BOOL gpu_start(void);
/// A guest program connected (fd belongs to the renderer from now on).
void gpu_accept(int fd);
/// Every program's connection is closed (the machine stopped).
void gpu_reset(void);
/// "Apple M4, OpenGL 4.1 ..."
NSString * _Nonnull gpu_name(void);
/// Programs connected, draws and bytes received since the start.
void gpu_stats(uint32_t * _Nonnull clients, uint64_t * _Nonnull draws, uint64_t * _Nonnull bytes);
