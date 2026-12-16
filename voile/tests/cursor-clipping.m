/* The native handler should agree with Win32's cursor position. A hidden
 * window records AppKit's confinement rect without confining the real mouse. */
#import "../../dlls/winemac.drv/cocoa_cursorclipping.m"

bool retina_on;
static NSWindow *owner;
static CGFloat desktopHeight = 900;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wincomplete-implementation"
@implementation WineApplicationController
@dynamic keyboardType, lastFlagsChanged, displaysTemporarilyUncapturedForDialog, temporarilyIgnoreResignEventsForDialog;
@dynamic explicitAppUserModelID, clippingCursor, lastSetCursorPositionTime;
+ (WineApplicationController *)sharedController
{
    static WineApplicationController *controller;
    if (!controller) controller = [WineApplicationController new];
    return controller;
}
- (WineWindow *)frontWineWindow { return (WineWindow *)owner; }
- (void)flipRect:(NSRect *)r { r->origin.y = desktopHeight - NSMaxY(*r); }
@end
#pragma clang diagnostic pop

@interface TestWindow : NSWindow
@property (nonatomic) NSRect recorded;
@end
@implementation TestWindow
- (void)setMouseConfinementRect:(NSRect)rect { self.recorded = rect; }
@end

static unsigned int failures;
static void check_rect(const char *what, NSRect actual, NSRect expected)
{
    if (NSEqualRects(actual, expected)) return;
    fprintf(stderr, "%s got %s, expected %s\n", what, NSStringFromRect(actual).UTF8String,
            NSStringFromRect(expected).UTF8String);
    failures++;
}

static void check_position(CGRect rect, CGPoint position, CGPoint expected)
{
    rect = cgrect_mac_from_win(rect);
    position = cgpoint_mac_from_win(position);
    clip_cursor_location(rect, &position);
    position = cgpoint_win_from_mac(position);
    if (CGPointEqualToPoint(position, expected)) return;
    fprintf(stderr, "retina=%d got %s, expected %s\n", retina_on, NSStringFromPoint(position).UTF8String,
            NSStringFromPoint(expected).UTF8String);
    failures++;
}

int main(void)
{
    @autoreleasepool {
        for (int i = 0; i < 2; i++) {
            retina_on = i;
            check_position(CGRectMake(100, 200, 1, 1), CGPointMake(100, 200), CGPointMake(100, 200));
            check_position(CGRectMake(100, 200, 1, 1), CGPointMake(90, 210), CGPointMake(100, 200));
            check_position(CGRectMake(-80, 20, 40, 100), CGPointMake(0, 130), CGPointMake(-41, 119));
            check_position(CGRectMake(-80, 20, 40, 100), CGPointMake(-49, 91), CGPointMake(-49, 91));
        }

        [NSApplication sharedApplication];
        retina_on = false;
        TestWindow *window = [[TestWindow alloc] initWithContentRect:NSMakeRect(10, 300, 600, 600)
                                                          styleMask:NSWindowStyleMaskBorderless
                                                            backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        owner = window;
        WineConfinementClipCursorHandler *handler = [WineConfinementClipCursorHandler new];
        if (![handler startClippingCursor:CGRectMake(100, 200, 80, 60)]) return 1;
        check_rect("initial", window.recorded, NSMakeRect(90, 340, 80, 60));
        [window setFrameOrigin:NSMakePoint(40, 300)];
        check_rect("move", window.recorded, NSMakeRect(60, 340, 80, 60));
        [window setFrame:NSMakeRect(40, 300, 100, 600) display:NO];
        check_rect("resize", window.recorded, NSMakeRect(60, 340, 40, 60));
        check_rect("intersection", handler.heldCursorRect, NSMakeRect(100, 200, 40, 60));
        retina_on = true;
        [handler setRetinaMode:YES];
        check_rect("retina", window.recorded, NSMakeRect(10, 470, 40, 30));
        desktopHeight += 20;
        [[NSNotificationCenter defaultCenter] postNotificationName:NSApplicationDidChangeScreenParametersNotification object:NSApp];
        check_rect("screen", window.recorded, NSMakeRect(10, 490, 40, 30));
        [window setFrameOrigin:NSMakePoint(300, 300)];
        check_rect("no overlap", window.recorded, NSZeroRect);
        [window setFrameOrigin:NSMakePoint(45, 300)];
        check_rect("back", window.recorded, NSMakeRect(5, 490, 40, 30));
        [handler stopClippingCursor];
        [window setFrameOrigin:NSMakePoint(50, 300)];
        check_rect("stopped", window.recorded, NSZeroRect);
        if (![handler startClippingCursor:CGRectMake(50, 100, 40, 30)]) return 1;
        check_rect("new lock", window.recorded, NSMakeRect(0, 490, 40, 30));
        [window close];
        if (handler.clippingCursor) {
            fprintf(stderr, "closed window kept its lock\n");
            failures++;
        }
        check_rect("closed", window.recorded, NSZeroRect);
        [handler release];
        [window release];
    }
    printf("cursor clipping: %u failures\n", failures);
    return failures != 0;
}
