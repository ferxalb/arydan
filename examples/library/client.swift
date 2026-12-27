// Calls the library of parts.ery from Swift, by the header that Erydan made:
//   swiftc -import-objc-header parts.h client.swift parts.a -o client
var sum: UInt32 = 0
let text = Array("Wikipedia".utf8)
var trap = text.withUnsafeBufferPointer {
    ery_checksum($0.baseAddress, $0.count, &sum)
}
precondition(trap.code == 0 && sum == 0x11e6_0398)

// The buffer is the caller's. A trap is a value, and what was done stays done.
var values: [Int32] = [1, 2, Int32.max, 4]
trap = values.withUnsafeMutableBufferPointer {
    ery_increase($0.baseAddress, $0.count, 1)
}
precondition(trap.code == 401 && values == [2, 3, Int32.max, 4])
print("ok")
