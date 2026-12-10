#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class Grabacion;

/// Los micrófonos y las salidas que hay, cuáles se eligieron para grabar y, antes de grabar, los niveles de lo elegido
/// (un `taqui --etapa previa` aparte). Sin elegir nada se sigue al predeterminado del sistema.
class Dispositivos : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("La crea la aplicación")
    /// Cada uno con `id`, `etiqueta` y `predeterminado`; el primero, con id vacío, es «seguir al predeterminado».
    Q_PROPERTY(QVariantList microfonos READ microfonos NOTIFY lista)
    Q_PROPERTY(QVariantList salidas READ salidas NOTIFY lista)
    Q_PROPERTY(QString micElegido READ micElegido NOTIFY eleccion)
    Q_PROPERTY(QString salidaElegida READ salidaElegida NOTIFY eleccion)
    Q_PROPERTY(QString problema READ problema NOTIFY lista)
    Q_PROPERTY(bool mirando READ mirando WRITE ponerMirando NOTIFY previa)  ///< hay que mostrar los niveles
    Q_PROPERTY(bool grabando READ grabando WRITE ponerGrabando NOTIFY previa)  ///< mientras se graba no se mira ni se elige
    Q_PROPERTY(bool previaActiva READ previaActiva NOTIFY previa)
    Q_PROPERTY(QString problemaDePrevia READ problemaDePrevia NOTIFY previa)
    Q_PROPERTY(double micDb READ micDb NOTIFY medida)  ///< dBFS de lo que llega
    Q_PROPERTY(double micPicoDb READ micPicoDb NOTIFY medida)
    Q_PROPERTY(double sistemaDb READ sistemaDb NOTIFY medida)
    Q_PROPERTY(double sistemaPicoDb READ sistemaPicoDb NOTIFY medida)
    Q_PROPERTY(QString micEquipo READ micEquipo NOTIFY medida)
    Q_PROPERTY(QString sistemaEquipo READ sistemaEquipo NOTIFY medida)

public:
    explicit Dispositivos(QString programa, QObject* parent = nullptr);
    ~Dispositivos() override;

    QVariantList microfonos() const { return microfonos_; }
    QVariantList salidas() const { return salidas_; }
    QString micElegido() const { return mic_elegido_; }
    QString salidaElegida() const { return salida_elegida_; }
    QString problema() const { return problema_; }
    bool mirando() const { return mirando_; }
    void ponerMirando(bool mirando);
    bool grabando() const { return grabando_; }
    void ponerGrabando(bool grabando);
    bool previaActiva() const { return previa_.state() != QProcess::NotRunning; }
    QString problemaDePrevia() const { return problema_de_previa_; }
    double micDb() const { return niveles_[0].db; }
    double micPicoDb() const { return niveles_[0].pico_db; }
    double sistemaDb() const { return niveles_[1].db; }
    double sistemaPicoDb() const { return niveles_[1].pico_db; }
    QString micEquipo() const { return niveles_[0].equipo; }
    QString sistemaEquipo() const { return niveles_[1].equipo; }

    /// Con qué se graba, como ids: los dos vacíos si no se eligió nada (se sigue a los predeterminados); si se eligió
    /// uno solo, el otro es el predeterminado de ahora. Lo elegido que ya no está se pasa igual: grabar dice que no existe
    /// en vez de grabar con otro micrófono sin avisar. Vacíos también si no se pudo saber qué hay.
    QString micResuelto() const;
    QString sistemaResuelto() const;

    /// Elige con qué grabar; un id vacío es seguir al predeterminado.
    Q_INVOKABLE void elegirMic(const QString& id);
    Q_INVOKABLE void elegirSalida(const QString& id);
    /// Vuelve a mirar qué hay.
    Q_INVOKABLE void actualizar();

signals:
    void lista();
    void eleccion();
    void previa();
    void medida();
    void equipos();  ///< cambió con qué se grabaría: avisar a quien graba

private:
    struct Nivel {
        double db = -120, pico_db = -120;
        QString equipo;
    };
    struct Dispositivo {
        QString id, nombre;
        bool entrada = false, predeterminado = false;
    };

    void leer_lista();
    void leer_previa();
    void arrancar_previa();
    void parar_previa();
    void reiniciar_previa();
    QString predeterminado(bool entrada) const;
    QVariantList opciones(bool entrada, const QString& elegido) const;
    QString firma() const;
    void cambio_la_eleccion();

    QString programa_, problema_, problema_de_previa_, errores_de_lista_, errores_de_previa_;
    QString mic_elegido_, salida_elegida_, firma_vista_;
    QVariantList microfonos_, salidas_;
    std::vector<Dispositivo> hay_;
    bool hay_lista_ = false, mirando_ = false, grabando_ = false;
    QProcess listador_, previa_;
    QTimer vuelta_;
    Nivel niveles_[2];
};

/// Que la grabación use lo elegido, y que no se mire ni se elija mientras graba.
void conectar(Dispositivos& dispositivos, Grabacion& grabacion);
