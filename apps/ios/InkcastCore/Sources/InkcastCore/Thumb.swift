/// A small grey copy of the flattened page, compared from tick to tick to see whether the page changed.
public struct Thumb: Equatable, Sendable {
    public let width: Int
    public let height: Int
    public let pixels: [UInt8]

    public init(width: Int, height: Int, pixels: [UInt8]) {
        precondition(pixels.count == width * height, "a \(width)x\(height) thumb needs \(width * height) pixels, got \(pixels.count)")
        self.width = width
        self.height = height
        self.pixels = pixels
    }

    /// Greys RGBA bytes, four to a pixel, with the Rec. 601 weights.
    public init(width: Int, height: Int, rgba: [UInt8]) {
        precondition(rgba.count == width * height * 4, "a \(width)x\(height) thumb needs \(width * height * 4) RGBA bytes, got \(rgba.count)")
        let pixels = (0..<width * height).map { (i: Int) -> UInt8 in
            let red: Int = Int(rgba[i * 4]) * 299
            let green: Int = Int(rgba[i * 4 + 1]) * 587
            let blue: Int = Int(rgba[i * 4 + 2]) * 114
            return UInt8((red + green + blue) / 1000)
        }
        self.init(width: width, height: height, pixels: pixels)
    }

    /// How many pixels differ from `other` by more than `threshold` grey levels; all of them if the sizes differ.
    public func changedPixels(from other: Thumb, threshold: Int) -> Int {
        guard other.width == width, other.height == height else {
            return pixels.count
        }
        return zip(pixels, other.pixels).reduce(0) { count, pair in
            abs(Int(pair.0) - Int(pair.1)) > threshold ? count + 1 : count
        }
    }
}
