// SPDX-License-Identifier: GPL-3.0-or-later
// Print the window number of the largest on-screen window owned by the
// given process name (default PCSX2), for `screencapture -l`.
import CoreGraphics
import Foundation

let owner = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "PCSX2"
let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]] ?? []
let best = list
	.filter { ($0[kCGWindowOwnerName as String] as? String) == owner }
	.max { a, b in
		func area(_ w: [String: Any]) -> Double {
			let r = w[kCGWindowBounds as String] as? [String: Double] ?? [:]
			return (r["Width"] ?? 0) * (r["Height"] ?? 0)
		}
		return area(a) < area(b)
	}
if let id = best?[kCGWindowNumber as String] as? Int { print(id) } else { exit(1) }
