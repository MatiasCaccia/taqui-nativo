#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

class Biblioteca;

/// «Exportar y borrar el audio» desde la ventana: primero muestra qué va a pasar y recién con la confirmación lo hace.
/// Pasar a otra reunión lo cierra, salvo que esté borrando: eso sigue y al volver se ve cómo quedó.
/// Revisar el audio y borrarlo tardan segundos en una reunión larga, así que se hacen en otro hilo.
class Exportacion : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("La crea la aplicación")
    Q_PROPERTY(bool abierta READ abierta NOTIFY cambio)
    Q_PROPERTY(QString destino READ destino NOTIFY cambio)
    Q_PROPERTY(QString archivo READ archivo NOTIFY cambio)
    Q_PROPERTY(QStringList aBorrar READ aBorrar NOTIFY cambio)
    Q_PROPERTY(QStringList conservados READ conservados NOTIFY cambio)
    Q_PROPERTY(bool yaExportada READ yaExportada NOTIFY cambio)
    Q_PROPERTY(bool confirmable READ confirmable NOTIFY cambio)
    Q_PROPERTY(QString hecho READ hecho NOTIFY cambio)
    Q_PROPERTY(QString problema READ problema NOTIFY cambio)
    Q_PROPERTY(bool trabajando READ trabajando NOTIFY cambio)
    Q_PROPERTY(bool borrando READ borrando NOTIFY cambio)

public:
    /// `destino` es la carpeta donde se propone dejar la transcripción.
    explicit Exportacion(QString destino, QObject* parent = nullptr);

    bool abierta() const { return !pedida_.isEmpty() && pedida_ == mirando_; }
    QString destino() const { return destino_; }
    QString archivo() const { return archivo_; }  ///< el nombre que va a tener la transcripción
    QStringList aBorrar() const { return aBorrar_; }
    QStringList conservados() const { return conservados_; }
    bool yaExportada() const { return yaExportada_; }
    bool confirmable() const { return confirmable_; }
    QString hecho() const { return hecho_; }  ///< lo que pasó, una vez confirmado
    QString problema() const { return problema_; }
    bool trabajando() const { return leyendo_ || borrando_; }
    bool borrando() const { return borrando_; }  ///< en la reunión que sea: se borra de a una

    void mirar(const QString& reunion);
    /// Muestra qué se exportaría y qué se borraría, sin tocar nada.
    Q_INVOKABLE void pedir(const QString& reunion);
    Q_INVOKABLE void elegirDestino(const QUrl& carpeta);
    Q_INVOKABLE void confirmar();
    Q_INVOKABLE void volver();

signals:
    void cambio();
    void borrada(const QString& reunion);
    void destinoCambio();

private:
    void olvidar();

    QString destino_, mirando_, pedida_, archivo_, hecho_, problema_;
    QStringList aBorrar_, conservados_;
    bool yaExportada_ = false, confirmable_ = false, leyendo_ = false, borrando_ = false;
    int pedido_ = 0;  ///< para descartar la respuesta a algo que ya no se está mirando
    QThreadPool hilos_;
};

/// Que se cierre al cambiar de reunión y la biblioteca vuelva a leer lo que quedó.
void conectar(Exportacion& exportacion, Biblioteca& biblioteca);
