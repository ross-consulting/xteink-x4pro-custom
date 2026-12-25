"""
PlatformIO pre script: compile the page drawing, font, layout and unpacking code for speed (-O2).

The whole firmware at -O2 does not fit the app partition, so everything else stays at -Os.
"""

Import("env")  # noqa: F821  -- provided by PlatformIO at script load

HOT_SOURCES = (
    "*/lib/GfxRenderer/*",
    "*/lib/EpdFont/EpdFont.cpp",
    "*/lib/EpdFont/SdCardFont.cpp",
    "*/lib/EpdFont/TtfEpdFont.cpp",
    "*/lib/EpdFont/FontDecompressor.cpp",
    "*/lib/EpdFont/ComplexShaper.cpp",
    "*/lib/Epub/Epub/Page.cpp",
    "*/lib/Epub/Epub/ParsedText.cpp",
    "*/lib/Epub/Epub/blocks/*",
    "*/lib/Epub/Epub/parsers/ChapterHtmlSlimParser.cpp",
    "*/lib/MiniBidi/*",
    "*/lib/Utf8/*",
    "*/lib/expat/*",
    "*/lib/miniz/*",
    "*/libs/font/FreeInkFont/*",
    "*/libs/display/FreeInkDisplay/*",
    "*/JPEGDEC/*",
    "*/PNGdec/*",
)


def optimize_for_speed(env, node):
    flags = [flag for flag in env["CCFLAGS"] if flag != "-Os"]
    return env.Object(node, CCFLAGS=flags + ["-O2"])


for pattern in HOT_SOURCES:
    env.AddBuildMiddleware(optimize_for_speed, pattern)  # noqa: F821
