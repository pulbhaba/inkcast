/// A point in the upright camera image, as fractions of its width and height, with y growing downwards.
public struct Corner: Equatable, Sendable {
    public var x: Double
    public var y: Double

    public init(x: Double, y: Double) {
        self.x = x
        self.y = y
    }
}

public struct PixelSize: Equatable, Sendable {
    public var width: Int
    public var height: Int

    public init(width: Int, height: Int) {
        self.width = width
        self.height = height
    }
}

/// The page's four corners, clockwise from the top left, as fractions of the upright camera image.
public struct PageQuad: Equatable, Sendable {
    public var topLeft: Corner
    public var topRight: Corner
    public var bottomRight: Corner
    public var bottomLeft: Corner

    public init(topLeft: Corner, topRight: Corner, bottomRight: Corner, bottomLeft: Corner) {
        self.topLeft = topLeft
        self.topRight = topRight
        self.bottomRight = bottomRight
        self.bottomLeft = bottomLeft
    }

    /// A page outline in the middle of the frame, to drag onto the real page.
    public static let standard = PageQuad(
        topLeft: Corner(x: 0.15, y: 0.1),
        topRight: Corner(x: 0.85, y: 0.1),
        bottomRight: Corner(x: 0.85, y: 0.9),
        bottomLeft: Corner(x: 0.15, y: 0.9)
    )

    public var corners: [Corner] { [topLeft, topRight, bottomRight, bottomLeft] }

    /// This quad with corner `index` (0 is the top left, then clockwise) moved to `to`, kept inside the image.
    public func moved(_ index: Int, to: Corner) -> PageQuad {
        let corner = Corner(x: min(max(to.x, 0), 1), y: min(max(to.y, 0), 1))
        var quad = self
        switch index {
        case 0: quad.topLeft = corner
        case 1: quad.topRight = corner
        case 2: quad.bottomRight = corner
        case 3: quad.bottomLeft = corner
        default: preconditionFailure("a quad has corners 0 to 3, not \(index)")
        }
        return quad
    }

    /// The flattened page's size for an image of `imageWidth` by `imageHeight`: its aspect from the mean lengths of
    /// opposite edges, scaled so the long side is at most `longSide`. Never larger than the page's own pixels.
    public func flattenedSize(imageWidth: Int, imageHeight: Int, longSide: Int) -> PixelSize {
        func length(_ a: Corner, _ b: Corner) -> Double {
            let dx = (a.x - b.x) * Double(imageWidth)
            let dy = (a.y - b.y) * Double(imageHeight)
            return (dx * dx + dy * dy).squareRoot()
        }
        let width = (length(topLeft, topRight) + length(bottomLeft, bottomRight)) / 2
        let height = (length(topLeft, bottomLeft) + length(topRight, bottomRight)) / 2
        let scale = min(1, Double(longSide) / max(width, height, 1))
        return PixelSize(width: max(1, Int((width * scale).rounded())), height: max(1, Int((height * scale).rounded())))
    }

    /// Whether `point` is inside the quad, by counting edge crossings of a ray to the right.
    public func contains(_ point: Corner) -> Bool {
        var inside = false
        let points = corners
        for i in points.indices {
            let a = points[i]
            let b = points[(i + 1) % points.count]
            if (a.y > point.y) != (b.y > point.y), point.x < a.x + (point.y - a.y) / (b.y - a.y) * (b.x - a.x) {
                inside.toggle()
            }
        }
        return inside
    }
}
