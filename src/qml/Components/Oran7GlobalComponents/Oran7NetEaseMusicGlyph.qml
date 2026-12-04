import QtQuick
import QtQuick.Shapes as Shapes

Shapes.Shape {
    id: neteaseGlyph
    preferredRendererType: Shapes.Shape.CurveRenderer

    Shapes.ShapePath {
        scale: Qt.size(neteaseGlyph.width / 24, neteaseGlyph.height / 24)
        fillColor: "transparent"
        strokeColor: "#fc3d49"
        strokeWidth: 2
        capStyle: Shapes.ShapePath.RoundCap
        joinStyle: Shapes.ShapePath.RoundJoin
        PathSvg {
            path: "M9.1 4.5 C5.8 5.7 3.8 8.8 3.8 12.1 C3.8 17 7.4 20.4 12.1 20.4 "
                + "C16.5 20.4 20.2 17.1 20.2 13.2 C20.2 9.3 17.1 6.9 13.5 7.3 "
                + "C10.7 7.6 8.9 9.5 9.1 12.2 C9.3 14.2 10.6 15.2 12.4 15.2 "
                + "C14.6 15.2 15.5 13.4 15 11.5 L13.8 5.9 C13.4 3.7 14.5 2.3 16 2.3 "
                + "C16.8 2.3 17.5 2.6 18.1 3.3"
        }
    }
}
