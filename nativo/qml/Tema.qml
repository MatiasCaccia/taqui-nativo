pragma Singleton
import QtQuick

// Colores de la sección 6 del plan (docs/refactor-nativo/PLAN.md).
QtObject {
    property string modo: "sistema" // sistema | claro | oscuro
    readonly property bool oscuro: modo === "oscuro" || (modo === "sistema" && Application.styleHints.colorScheme === Qt.Dark)

    readonly property color identidad: oscuro ? "#A47864" : "#85CED1"
    readonly property color fondo: oscuro ? "#18110E" : "#EEF9FA"
    readonly property color superficie: oscuro ? "#261C17" : "#FFFFFF"
    readonly property color suave: oscuro ? "#453026" : "#CEF0F1"
    readonly property color texto: oscuro ? "#F6ECE8" : "#0B2425"
    readonly property color secundario: oscuro ? "#C9B6AE" : "#345758"
    readonly property color accion: oscuro ? "#DAA389" : "#0C5E61"
    readonly property color sobreAccion: oscuro ? "#190F0A" : "#FFFFFF"
    readonly property color borde: oscuro ? "#9A7767" : "#4C8588"
    readonly property color foco: oscuro ? "#EDBFAA" : "#085255"
    readonly property color cuidado: oscuro ? "#E0B24A" : "#8A5A00"
    readonly property color grabacion: oscuro ? "#FF8A7A" : "#B3261E"
}
