// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "InPraiseDomain",
    platforms: [
        .iOS(.v16),
        .macOS(.v13)
    ],
    products: [
        .library(
            name: "InPraiseDomain",
            targets: ["InPraiseDomain"]
        ),
        .library(
            name: "InPraisePlatformAdapters",
            targets: ["InPraisePlatformAdapters"]
        )
    ],
    targets: [
        .target(
            name: "InPraiseDomain"
        ),
        .target(
            name: "InPraisePlatformAdapters",
            dependencies: ["InPraiseDomain"]
        ),
        .testTarget(
            name: "InPraiseDomainTests",
            dependencies: ["InPraiseDomain"],
            resources: [
                .copy("Fixtures")
            ]
        ),
        .testTarget(
            name: "InPraisePlatformAdaptersTests",
            dependencies: ["InPraisePlatformAdapters", "InPraiseDomain"]
        )
    ]
)
