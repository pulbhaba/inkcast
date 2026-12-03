import CoreImage
import CoreImage.CIFilterBuiltins
import InkcastCore

/// Core Image steps of each tick: flattening the page, shrinking it to a thumb and encoding it as a JPEG.
struct PageImages {
    /// The long side of a saved page, as the server expects it.
    static let pageLongSide = 1600
    private static let thumbLongSide = 160
    private static let jpegQuality = 0.7

    private let context = CIContext()

    /// The page inside `quad`, warped to a rectangle; nil when the corners don't outline a page.
    func flatten(_ image: CIImage, quad: PageQuad) -> CIImage? {
        let extent = image.extent
        // Core Image's y axis grows upwards; the quad's grows downwards.
        func point(_ corner: Corner) -> CGPoint {
            CGPoint(x: extent.minX + corner.x * extent.width, y: extent.minY + (1 - corner.y) * extent.height)
        }
        let filter = CIFilter.perspectiveCorrection()
        filter.inputImage = image
        filter.topLeft = point(quad.topLeft)
        filter.topRight = point(quad.topRight)
        filter.bottomRight = point(quad.bottomRight)
        filter.bottomLeft = point(quad.bottomLeft)
        guard let warped = filter.outputImage, !warped.extent.isInfinite, warped.extent.width >= 1, warped.extent.height >= 1 else {
            return nil
        }
        let size = quad.flattenedSize(imageWidth: Int(extent.width), imageHeight: Int(extent.height), longSide: Self.pageLongSide)
        return resized(warped, to: size)
    }

    func thumb(_ page: CIImage) -> Thumb {
        let scale = Double(Self.thumbLongSide) / max(page.extent.width, page.extent.height)
        let width = max(1, Int((page.extent.width * scale).rounded()))
        let height = max(1, Int((page.extent.height * scale).rounded()))
        var rgba = [UInt8](repeating: 0, count: width * height * 4)
        context.render(
            resized(page, to: PixelSize(width: width, height: height)),
            toBitmap: &rgba,
            rowBytes: width * 4,
            bounds: CGRect(x: 0, y: 0, width: width, height: height),
            format: .RGBA8,
            colorSpace: CGColorSpace(name: CGColorSpace.sRGB)
        )
        return Thumb(width: width, height: height, rgba: rgba)
    }

    func jpeg(_ page: CIImage) -> Data? {
        context.jpegRepresentation(
            of: page,
            colorSpace: CGColorSpace(name: CGColorSpace.sRGB)!,
            options: [kCGImageDestinationLossyCompressionQuality as CIImageRepresentationOption: Self.jpegQuality]
        )
    }

    /// `image` scaled with Lanczos to exactly `size`, with its origin at zero.
    private func resized(_ image: CIImage, to size: PixelSize) -> CIImage {
        let atOrigin = image.transformed(by: CGAffineTransform(translationX: -image.extent.minX, y: -image.extent.minY))
        let scaleX = Double(size.width) / atOrigin.extent.width
        let scaleY = Double(size.height) / atOrigin.extent.height
        let filter = CIFilter.lanczosScaleTransform()
        filter.inputImage = atOrigin
        filter.scale = Float(scaleY)
        filter.aspectRatio = Float(scaleX / scaleY)
        let scaled = filter.outputImage ?? atOrigin.transformed(by: CGAffineTransform(scaleX: scaleX, y: scaleY))
        return scaled.cropped(to: CGRect(x: 0, y: 0, width: size.width, height: size.height))
    }
}
