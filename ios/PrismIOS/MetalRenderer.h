#import <CoreVideo/CoreVideo.h>
#import <MetalKit/MetalKit.h>

NS_ASSUME_NONNULL_BEGIN

@interface PrismMetalRenderer : NSObject <MTKViewDelegate>
@property(nonatomic, readonly, nullable) id<MTLDevice> device;
@property(nonatomic, readonly, nullable) NSString *startupError;
@property(nonatomic, readonly) NSString *projectName;
@property(nonatomic, readonly) NSString *summary;
@property(nonatomic, readonly) NSInteger outputWidth;
@property(nonatomic, readonly) NSInteger outputHeight;
@property(nonatomic, readonly) NSInteger outputFPS;
@property(nonatomic, readonly) double duration;
@property(nonatomic) double previewTime;

- (nullable NSString *)loadScene:(NSURL *)url NS_SWIFT_NAME(loadScene(_:));
- (nullable NSString *)renderBuffer:(CVPixelBufferRef)buffer seconds:(double)seconds
    NS_SWIFT_NAME(renderBuffer(_:seconds:));
- (void)resetExportTarget;
@end

NS_ASSUME_NONNULL_END
