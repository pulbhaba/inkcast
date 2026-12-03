import Foundation
import InkcastCore
import XCTest

final class PhoneMessageTests: XCTestCase {
    func testHelloMatchesTheProtocolExample() throws {
        let hello = PhoneMessage.hello(pairingToken: "pt_7Hc2XqLmN4vR9sKd")
        XCTAssertEqual(try json(Data(hello.utf8)), try example("hello"))
    }

    func testHeartbeatMatchesTheProtocolExample() throws {
        let heartbeat = PhoneMessage.heartbeat(sentAt: 1_796_263_201_500)
        XCTAssertEqual(try json(Data(heartbeat.utf8)), try example("heartbeat"))
    }

    func testFrameIsALengthPrefixedHeaderThenTheJPEG() throws {
        let jpeg: [UInt8] = [0xff, 0xd8, 0xff, 0xd9]
        let message = PhoneMessage.frame(seq: 12, capturedAt: 1_796_263_200_000, jpeg: jpeg)
        let length = Int(message[0]) << 24 | Int(message[1]) << 16 | Int(message[2]) << 8 | Int(message[3])
        XCTAssertEqual(message.count, 4 + length + jpeg.count)
        XCTAssertEqual(try json(Data(message[4..<4 + length])), try example("frame"))
        XCTAssertEqual(Array(message[(4 + length)...]), jpeg)
    }

    func testFrameLengthIsBigEndian() {
        let message = PhoneMessage.frame(seq: 1, capturedAt: 0, jpeg: [])
        XCTAssertEqual(Array(message[0..<3]), [0, 0, 0])
        XCTAssertEqual(Int(message[3]), message.count - 4)
    }

    func testHelloEscapesTheToken() throws {
        let hello = PhoneMessage.hello(pairingToken: "a\"b\\c\n")
        XCTAssertEqual(try json(Data(hello.utf8))["pairingToken"] as? String, "a\"b\\c\n")
    }

    private func json(_ data: Data) throws -> NSDictionary {
        try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? NSDictionary)
    }

    /// protocol/examples/phone-message/<name>.json, which the server's and the web's tests parse too.
    private func example(_ name: String) throws -> NSDictionary {
        var root = URL(fileURLWithPath: #filePath)
        for _ in 0..<6 {
            root.deleteLastPathComponent()
        }
        let file = root.appendingPathComponent("protocol/examples/phone-message/\(name).json")
        return try json(Data(contentsOf: file))
    }
}
