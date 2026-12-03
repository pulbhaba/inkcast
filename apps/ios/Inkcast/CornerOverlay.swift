import InkcastCore
import SwiftUI

/// Draws the page outline over the preview and, while `enabled`, lets each corner be dragged. The preview is fitted
/// to the view (`resizeAspect`), so the image sits in a centred rectangle and corners map onto that rectangle.
struct CornerOverlay: View {
    let quad: PageQuad
    let imageAspect: Double
    let enabled: Bool
    let onMove: (Int, Corner) -> Void

    private static let grabRadius = 48.0

    @State private var dragging: Int?
    @State private var dragStarted = false

    var body: some View {
        GeometryReader { geometry in
            let image = fitted(geometry.size)
            let points = quad.corners.map { point($0, in: image) }
            let color = enabled ? Color.cyan : Color.green
            ZStack {
                Path { path in
                    path.addLines(points)
                    path.closeSubpath()
                }
                .stroke(color, lineWidth: 3)
                if enabled {
                    ForEach(points.indices, id: \.self) { index in
                        Circle().fill(color).frame(width: 24, height: 24).position(points[index])
                    }
                }
            }
            .contentShape(Rectangle())
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { drag in
                        if !dragStarted {
                            dragStarted = true
                            dragging = nearest(to: drag.startLocation, among: points)
                        }
                        if let dragging {
                            onMove(dragging, corner(drag.location, in: image))
                        }
                    }
                    .onEnded { _ in
                        dragStarted = false
                        dragging = nil
                    },
                including: enabled ? .all : .subviews
            )
        }
    }

    private func nearest(to location: CGPoint, among points: [CGPoint]) -> Int? {
        let distances = points.map { hypot($0.x - location.x, $0.y - location.y) }
        guard let closest = distances.indices.min(by: { distances[$0] < distances[$1] }), distances[closest] <= Self.grabRadius else {
            return nil
        }
        return closest
    }

    /// Where an image of width over height `imageAspect` sits when fitted, centred, into `size`.
    private func fitted(_ size: CGSize) -> CGRect {
        let width = min(size.width, size.height * imageAspect)
        let height = width / imageAspect
        return CGRect(x: (size.width - width) / 2, y: (size.height - height) / 2, width: width, height: height)
    }

    private func point(_ corner: Corner, in image: CGRect) -> CGPoint {
        CGPoint(x: image.minX + corner.x * image.width, y: image.minY + corner.y * image.height)
    }

    private func corner(_ point: CGPoint, in image: CGRect) -> Corner {
        Corner(x: (point.x - image.minX) / image.width, y: (point.y - image.minY) / image.height)
    }
}
