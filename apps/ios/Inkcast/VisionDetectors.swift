import CoreVideo
import InkcastCore
import Vision

/// Finds hands with Vision's hand pose request. Only a hand over the page holds a tick back, so a hand resting beside
/// the sheet doesn't stop sending.
struct HandDetector {
    private static let minimumConfidence: Float = 0.3

    /// Whether any confident joint of any hand in the upright `frame` lies inside `quad`.
    func handOverPage(_ frame: CVPixelBuffer, quad: PageQuad) -> Bool {
        let request = VNDetectHumanHandPoseRequest()
        request.maximumHandCount = 2
        guard (try? VNImageRequestHandler(cvPixelBuffer: frame, orientation: .up).perform([request])) != nil else {
            return false
        }
        return (request.results ?? []).contains { hand in
            let joints = (try? hand.recognizedPoints(.all)) ?? [:]
            return joints.values.contains { joint in
                joint.confidence > Self.minimumConfidence && quad.contains(corner(joint.location))
            }
        }
    }
}

/// Finds the sheet of paper with Vision's document segmentation, to start the corners on it.
struct PageDetector {
    func detect(_ frame: CVPixelBuffer) -> PageQuad? {
        let request = VNDetectDocumentSegmentationRequest()
        guard (try? VNImageRequestHandler(cvPixelBuffer: frame, orientation: .up).perform([request])) != nil,
              let page = request.results?.first
        else {
            return nil
        }
        return PageQuad(
            topLeft: corner(page.topLeft),
            topRight: corner(page.topRight),
            bottomRight: corner(page.bottomRight),
            bottomLeft: corner(page.bottomLeft)
        )
    }
}

/// Vision's normalised points have y growing upwards; the quad's grows downwards.
private func corner(_ point: CGPoint) -> Corner {
    Corner(x: point.x, y: 1 - point.y)
}
