#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <vector>

#include "flujo/lectura.h"
#include "flujo/recuperacion.h"
#include "flujo/reuniones.h"

/// Las reuniones de una carpeta y la que se está mirando, como las usa la ventana. Solo lee.
class Biblioteca : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("La crea la aplicación")
    Q_PROPERTY(QString carpeta READ carpeta NOTIFY listaCambio)
    Q_PROPERTY(QVariantList reuniones READ reuniones NOTIFY listaCambio)
    Q_PROPERTY(int elegida READ elegida NOTIFY lecturaCambio)
    Q_PROPERTY(QString titulo READ titulo NOTIFY lecturaCambio)
    Q_PROPERTY(QStringList avisos READ avisos NOTIFY lecturaCambio)
    Q_PROPERTY(QVariantList turnos READ turnos NOTIFY lecturaCambio)
    Q_PROPERTY(QString problema READ problema NOTIFY lecturaCambio)
    Q_PROPERTY(QString detalle READ detalle NOTIFY lecturaCambio)
    Q_PROPERTY(bool reanudable READ reanudable NOTIFY lecturaCambio)
    Q_PROPERTY(QString seguirCon READ seguirCon NOTIFY lecturaCambio)
    Q_PROPERTY(bool nombrable READ nombrable NOTIFY lecturaCambio)
    Q_PROPERTY(bool borrable READ borrable NOTIFY lecturaCambio)
    Q_PROPERTY(QString interrumpida READ interrumpida NOTIFY lecturaCambio)  ///< el WAV elegido, si quedó a medias
    Q_PROPERTY(QString carpetaElegida READ carpetaElegida NOTIFY lecturaCambio)
    Q_PROPERTY(QString tema READ tema WRITE ponerTema NOTIFY temaCambio)

public:
    using QObject::QObject;

    QString carpeta() const { return carpeta_; }
    QVariantList reuniones() const { return reuniones_; }
    int elegida() const { return elegida_; }
    QString titulo() const { return titulo_; }
    QStringList avisos() const { return avisos_; }
    QVariantList turnos() const { return turnos_; }
    QString problema() const { return problema_; }
    QString detalle() const { return detalle_; }  ///< lo técnico, para «Avanzado»
    bool reanudable() const { return reanudable_; }
    QString seguirCon() const { return seguirCon_; }  ///< cómo se llama seguir con la que quedó sin terminar
    bool nombrable() const { return nombrable_; }
    bool borrable() const { return borrable_; }
    QString carpetaElegida() const;  ///< vacía si no hay nada elegido o es una grabación interrumpida
    QString interrumpida() const;
    /// La lista se está rehaciendo: lo que la ventana elija mientras tanto no cuenta.
    Q_INVOKABLE bool actualizando() const { return actualizando_; }
    QString tema() const { return tema_; }
    void ponerTema(const QString& tema);

    /// Muestra las reuniones de `carpeta`, de la más nueva a la más vieja, y antes las grabaciones interrumpidas de
    /// `carpeta/grabaciones`. Si ya era esa, sigue elegida la misma.
    void abrir(const QString& carpeta);
    Q_INVOKABLE void abrirUrl(const QUrl& carpeta) { abrir(carpeta.toLocalFile()); }
    Q_INVOKABLE void actualizar() { abrir(carpeta_); }
    /// Muestra la carpeta donde está esa reunión y la elige.
    void mostrar(const QString& reunion);
    Q_INVOKABLE void elegir(int indice);
    /// Pone en el portapapeles la transcripción que se está leyendo.
    Q_INVOKABLE bool copiar();

signals:
    void listaCambio();
    void lecturaCambio();
    void temaCambio();

private:
    void olvidarLectura();
    int posicionDe(const QString& reunion) const;
    QString claveDe(int posicion) const;  ///< la carpeta de la reunión o el WAV interrumpido de ese renglón

    QString carpeta_, titulo_, problema_, detalle_, tema_ = QStringLiteral("sistema");
    QString seguirCon_;
    bool reanudable_ = false, nombrable_ = false, borrable_ = false, actualizando_ = false;
    QStringList avisos_;
    QVariantList reuniones_, turnos_;
    std::vector<taqui::flujo::Interrumpida> interrumpidas_;  ///< los primeros renglones de la lista
    std::vector<taqui::flujo::Reunion> leidas_;              ///< los que siguen
    taqui::flujo::Lectura lectura_;
    int elegida_ = -1;
};
