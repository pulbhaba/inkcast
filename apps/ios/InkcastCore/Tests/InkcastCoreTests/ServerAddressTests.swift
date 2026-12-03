import InkcastCore
import XCTest

final class ServerAddressTests: XCTestCase {
    func testHostAndPortBecomeThePhoneURL() {
        XCTAssertEqual(ServerAddress("192.168.0.97:8686")?.url, "ws://192.168.0.97:8686/phone")
    }

    func testBareHostGetsTheDefaultPort() {
        XCTAssertEqual(ServerAddress(" inkcast.local ")?.url, "ws://inkcast.local:8686/phone")
    }

    func testFullURLIsKept() {
        let address = ServerAddress("ws://192.168.0.97:9000/phone")
        XCTAssertEqual(address?.url, "ws://192.168.0.97:9000/phone")
        XCTAssertEqual(address?.display, "192.168.0.97:9000")
    }

    func testURLWithoutPathGetsThePhonePath() {
        XCTAssertEqual(ServerAddress("WS://192.168.0.97:8686/")?.url, "ws://192.168.0.97:8686/phone")
        XCTAssertEqual(ServerAddress("ws://192.168.0.97")?.url, "ws://192.168.0.97:8686/phone")
    }

    func testBracketedIPv6HostKeepsItsColons() {
        XCTAssertEqual(ServerAddress("[fe80::1]")?.url, "ws://[fe80::1]:8686/phone")
        XCTAssertEqual(ServerAddress("[fe80::1]:9000")?.url, "ws://[fe80::1]:9000/phone")
    }

    func testRejectsWhatIsNotAnAddress() {
        XCTAssertNil(ServerAddress(""))
        XCTAssertNil(ServerAddress("   "))
        XCTAssertNil(ServerAddress("http://192.168.0.97:8686"))
        XCTAssertNil(ServerAddress("wss://192.168.0.97:8686"))
        XCTAssertNil(ServerAddress("192.168.0.97:"))
        XCTAssertNil(ServerAddress("192.168.0.97:99999"))
        XCTAssertNil(ServerAddress(":8686"))
        XCTAssertNil(ServerAddress("192.168 0.97"))
    }
}
