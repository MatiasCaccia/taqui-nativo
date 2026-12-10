#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include "audio/mezcla.h"

class Biblioteca;

/// La grabación que pide la ventana: un `taqui --etapa grabar` aparte, que al terminar deja la reunión en la lista
/// aunque la ventana ya no esté.
class Grabacion : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("La crea la aplicación")
    Q_PROPERTY(bool activa READ activa NOTIFY cambio)          ///< desde que se pide hasta que queda guardada
    Q_PROPERTY(bool terminando READ terminando NOTIFY cambio)  ///< ya se pidió terminar: está guardando
    Q_PROPERTY(bool llegando READ llegando NOTIFY medida)      ///< ya se está escribiendo audio
    Q_PROPERTY(QString reloj READ reloj NOTIFY medida)
    Q_PROPERTY(double micNivel READ micNivel NOTIFY medida)  ///< de 0 a 1, sobre −60 dB
    Q_PROPERTY(QString micTexto READ micTexto NOTIFY medida)
    Q_PROPERTY(double micDb READ micDb NOTIFY medida)  ///< dBFS de lo que se ve en la barra: RMS y pico del último tramo
    Q_PROPERTY(double micPicoDb READ micPicoDb NOTIFY medida)
    Q_PROPERTY(double sistemaDb READ sistemaDb NOTIFY medida)
    Q_PROPERTY(double sistemaPicoDb READ sistemaPicoDb NOTIFY medida)
    Q_PROPERTY(double sistemaNivel READ sistemaNivel NOTIFY medida)
    Q_PROPERTY(QString sistemaTexto READ sistemaTexto NOTIFY medida)
    Q_PROPERTY(double micVolumen READ micVolumen NOTIFY mezclador)  ///< en dB; en el mínimo, silencio
    Q_PROPERTY(bool micSilencio READ micSilencio NOTIFY mezclador)
    Q_PROPERTY(double sistemaVolumen READ sistemaVolumen NOTIFY mezclador)
    Q_PROPERTY(bool sistemaSilencio READ sistemaSilencio NOTIFY mezclador)
    Q_PROPERTY(bool satura READ satura NOTIFY medida)  ///< la mezcla de las dos tuvo que recortarse hace poco
    Q_PROPERTY(QString micEquipo READ micEquipo NOTIFY medida)  ///< con qué se graba, o que no hay con qué
    Q_PROPERTY(bool micAusente READ micAusente NOTIFY medida)
    Q_PROPERTY(QString sistemaEquipo READ sistemaEquipo NOTIFY medida)
    Q_PROPERTY(bool sistemaAusente READ sistemaAusente NOTIFY medida)
    Q_PROPERTY(bool recuperando READ recuperando NOTIFY recuperacion)  ///< se está trayendo una interrumpida
    Q_PROPERTY(QString problemaDeRecuperacion READ problemaDeRecuperacion NOTIFY recuperacion)
    Q_PROPERTY(QString problema READ problema NOTIFY cambio)
    Q_PROPERTY(QString aviso READ aviso CONSTANT)  ///< lo que hay que confirmar antes de grabar

public:
    explicit Grabacion(QString programa, QObject* parent = nullptr);
    ~Grabacion() override;

    bool activa() const { return activa_; }
    bool terminando() const { return terminando_; }
    bool llegando() const { return llegando_; }
    QString reloj() const;
    double micNivel() const { return fuentes_[0].nivel; }
    QString micTexto() const { return fuentes_[0].texto; }
    double sistemaNivel() const { return fuentes_[1].nivel; }
    QString sistemaTexto() const { return fuentes_[1].texto; }
    double micDb() const { return fuentes_[0].db; }
    double micPicoDb() const { return fuentes_[0].pico_db; }
    double sistemaDb() const { return fuentes_[1].db; }
    double sistemaPicoDb() const { return fuentes_[1].pico_db; }
    double micVolumen() const { return controles_[0].volumen_db; }
    bool micSilencio() const { return controles_[0].silencio; }
    double sistemaVolumen() const { return controles_[1].volumen_db; }
    bool sistemaSilencio() const { return controles_[1].silencio; }
    bool satura() const { return saturando_ > 0; }
    QString micEquipo() const { return fuentes_[0].equipo; }
    bool micAusente() const { return fuentes_[0].ausente; }
    QString sistemaEquipo() const { return fuentes_[1].equipo; }
    bool sistemaAusente() const { return fuentes_[1].ausente; }
    bool recuperando() const { return recuperacion_.state() != QProcess::NotRunning; }
    QString problemaDeRecuperacion() const { return problema_de_recuperacion_; }
    QString problema() const { return problema_; }
    QString aviso() const;

    /// Con qué dispositivos grabar la próxima vez, como ids; los dos vacíos es seguir a los predeterminados.
    void ponerEquipos(const QString& mic, const QString& sistema);
    /// Empieza a grabar para una reunión nueva dentro de `raiz`. Solo después de confirmar el aviso.
    Q_INVOKABLE void empezar(const QString& raiz);
    Q_INVOKABLE void terminar();
    /// El mezclador: `fuente` es 0 para el micrófono y 1 para el sistema. El volumen queda para la próxima grabación;
    /// el silencio, no.
    Q_INVOKABLE void ponerVolumen(int fuente, double db);
    Q_INVOKABLE void silenciar(int fuente, bool callada);
    /// Descarta el último problema.
    Q_INVOKABLE void olvidar();
    /// Trae a la lista la grabación interrumpida de ese WAV, como una reunión nueva al lado de su carpeta.
    Q_INVOKABLE void recuperar(const QString& wav);
    /// Deja de ofrecerla, sin borrar nada.
    Q_INVOKABLE void noAvisarMas(const QString& wav);

signals:
    void cambio();
    void medida();
    void mezclador();
    void volumenCambio();
    void recuperacion();
    void guardada(const QString& reunion);
    void quedaronCambios();  ///< la lista tiene que mirarse de nuevo: algo quedó a medias o se dejó de ofrecer

private:
    void pedir_que_termine();
    struct Fuente {
        double nivel = 0;
        double db = -120, pico_db = -120;
        QString texto;
        int saturada = 0, saturada_al_entrar = 0;  ///< cuántas medidas más se sigue avisando
        QString equipo;
        bool ausente = false;
    };

    void leer();
    void enviar(std::size_t fuente);
    void cerrar(const QString& problema);
    void cerrar_recuperacion(const QString& problema);

    QString programa_, carpeta_, problema_, errores_, mic_, sistema_;
    QProcess proceso_, recuperacion_;
    QString recuperada_, errores_de_recuperacion_, problema_de_recuperacion_;
    Fuente fuentes_[2];
    taqui::audio::Control controles_[2];
    int saturando_ = 0;  ///< cuántas medidas más se sigue avisando que la mezcla satura
    double segundos_ = 0;
    bool activa_ = false, terminando_ = false, llegando_ = false;
};

/// Que la biblioteca muestre la reunión cuando queda guardada.
void conectar(Grabacion& grabacion, Biblioteca& biblioteca);
