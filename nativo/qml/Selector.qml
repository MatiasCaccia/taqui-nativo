import QtQuick

// Sistema / Claro / Oscuro.
Opciones {
    rotulo: "Tema"
    opciones: [ { id: "sistema", nombre: "Sistema", obj: "modoSistema" },
                { id: "claro", nombre: "Claro", obj: "modoClaro" },
                { id: "oscuro", nombre: "Oscuro", obj: "modoOscuro" } ]
    elegida: Tema.modo
    onElegir: (cual) => Tema.modo = cual
}
