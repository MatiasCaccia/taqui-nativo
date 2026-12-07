#pragma once

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <string>

class Biblioteca;

/// El procesamiento que pide la ventana: un `taqui --etapa procesar` aparte, de a uno. La ventana no se congela y
/// cortar es pedirle que termine.
class Proceso : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Lo crea la aplicación")
    Q_PROPERTY(bool activo READ activo NOTIFY cambio)
    Q_PROPERTY(bool cortando READ cortando NOTIFY cambio)
    Q_PROPERTY(QString carpeta READ carpeta NOTIFY cambio)
    Q_PROPERTY(QString nombre READ nombre NOTIFY cambio)
    Q_PROPERTY(QVariantList etapas READ etapas NOTIFY cambio)
    Q_PROPERTY(int avance READ avance NOTIFY cambio)
    Q_PROPERTY(QString problema READ problema NOTIFY cambio)
    Q_PROPERTY(QString detalle READ detalle NOTIFY cambio)
    Q_PROPERTY(QString carpetaNuevas READ carpetaNuevas NOTIFY ajustesCambio)
    Q_PROPERTY(QString dispositivo READ dispositivo WRITE ponerDispositivo NOTIFY ajustesCambio)
    Q_PROPERTY(bool motoresFaltan READ motoresFaltan NOTIFY motoresCambio)
    Q_PROPERTY(QString comandoInstalar READ comandoInstalar CONSTANT)
    Q_PROPERTY(QString programa READ programa CONSTANT)

public:
    /// `programa` es el `taqui` que se llama; `raiz`, donde se crean las reuniones nuevas; `motores`, la carpeta de
    /// motores y modelos (vacía: la de siempre).
    Proceso(QString programa, QString raiz, QString motores = {}, QObject* parent = nullptr);
    ~Proceso() override;

    bool activo() const { return activo_; }
    bool cortando() const { return cortando_; }
    QString carpeta() const { return carpeta_; }  ///< la reunión en curso o la última
    QString nombre() const { return nombre_; }
    QVariantList etapas() const;
    int avance() const { return avance_; }       ///< el porcentaje de la etapa, o -1 si no lo informa
    QString problema() const { return problema_; }  ///< solo si no llegó a empezar; lo demás queda en la reunión
    QString detalle() const;                        ///< lo que fue diciendo, para «Avanzado»
    QString carpetaNuevas() const { return raiz_; }  ///< donde se crean las reuniones nuevas
    QString dispositivo() const { return dispositivo_; }  ///< auto, cpu o gpu
    void ponerDispositivo(const QString& dispositivo);
    Q_INVOKABLE void elegirCarpetaNuevas(const QUrl& carpeta);

    /// Si falta algún motor o modelo (solo mira que estén y su tamaño; cada uno se verifica al usarse).
    bool motoresFaltan() const { return motoresFaltan_; }
    /// El comando que los instala. Dentro de un AppImage es el archivo, no el programa montado.
    QString comandoInstalar() const;
    QString programa() const;
    Q_INVOKABLE void revisarMotores();

    /// Crea una reunión con esos audios, unidos en orden de nombre, y la procesa.
    Q_INVOKABLE void importar(const QList<QUrl>& audios);
    /// Sigue una reunión que quedó sin terminar.
    Q_INVOKABLE void reanudar(const QString& carpeta);
    Q_INVOKABLE void cancelar();
    /// Descarta el último problema.
    Q_INVOKABLE void olvidar();

signals:
    void cambio();
    void aparecio(const QString& carpeta);  ///< la reunión ya está anotada en el disco
    void paso(const QString& carpeta);      ///< empezó otra etapa: lo anotado en la reunión cambió
    void ajustesCambio();
    void motoresCambio();
    void completo(const QString& carpeta);  ///< terminó bien; sale después de `termino`
    void termino(const QString& carpeta);

private:
    void pedir_que_termine();
    void empezar(const QString& carpeta, const QString& nombre, const QStringList& audios);
    void leer();
    void entender(const std::string& linea);
    void cerrar(const QString& problema);

    QString programa_, raiz_, motores_, carpeta_, nombre_, problema_, errores_;
    QString dispositivo_ = QStringLiteral("auto");
    QStringList registro_;
    QProcess proceso_;
    int etapa_ = -1, hechas_ = 0, avance_ = -1;
    bool activo_ = false, cortando_ = false, empezo_ = false, motoresFaltan_ = false;
};

/// Que la biblioteca muestre la reunión cuando aparece y la vuelva a leer cuando termina.
void conectar(Proceso& proceso, Biblioteca& biblioteca);
