# What windeployqt copies and BATorrent never loads, as paths inside the bundle.
# trim-windows-bundle.ps1 removes them and check-windows-bundle.ps1 refuses them;
# [InstallDelete] in installer/batorrent.iss clears them from an older install.
#
# opengl32sw.dll: OpenGL drawn by the processor. The app draws with Direct3D, and
# falls back to Qt's software renderer when the graphics do not start.
# The styles: main.cpp sets Basic, and nothing in src/qml imports another.
@(
    "opengl32sw.dll"
    foreach ($style in "Fusion", "Imagine", "Material", "Universal") {
        "Qt6QuickControls2$style.dll"
        "Qt6QuickControls2${style}StyleImpl.dll"
        "qml\QtQuick\Controls\$style"
    }
)
