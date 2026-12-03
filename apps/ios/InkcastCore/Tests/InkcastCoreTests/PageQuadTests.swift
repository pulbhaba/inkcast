import InkcastCore
import XCTest

final class PageQuadTests: XCTestCase {
    private let square = PageQuad(
        topLeft: Corner(x: 0.25, y: 0.25),
        topRight: Corner(x: 0.75, y: 0.25),
        bottomRight: Corner(x: 0.75, y: 0.75),
        bottomLeft: Corner(x: 0.25, y: 0.75)
    )

    func testMovedCornerStaysInsideTheImage() {
        XCTAssertEqual(square.moved(1, to: Corner(x: 1.4, y: -0.2)).topRight, Corner(x: 1, y: 0))
    }

    func testFlattenedSizeKeepsThePageAspect() {
        // Half of a 2000x3000 image is 1000x1500, scaled down to a 1000 px long side.
        XCTAssertEqual(square.flattenedSize(imageWidth: 2000, imageHeight: 3000, longSide: 1000), PixelSize(width: 667, height: 1000))
    }

    func testFlattenedSizeNeverScalesUp() {
        XCTAssertEqual(square.flattenedSize(imageWidth: 1000, imageHeight: 1500, longSide: 1600), PixelSize(width: 500, height: 750))
    }

    func testContainsPointsInsideASkewedQuadOnly() {
        let skewed = PageQuad(
            topLeft: Corner(x: 0.3, y: 0.1),
            topRight: Corner(x: 0.9, y: 0.2),
            bottomRight: Corner(x: 0.8, y: 0.9),
            bottomLeft: Corner(x: 0.1, y: 0.8)
        )
        XCTAssertTrue(skewed.contains(Corner(x: 0.5, y: 0.5)))
        XCTAssertFalse(skewed.contains(Corner(x: 0.15, y: 0.15)))
        XCTAssertFalse(skewed.contains(Corner(x: 0.95, y: 0.5)))
    }
}
