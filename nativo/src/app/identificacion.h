#pragma once

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "audio/reproduccion.h"
#include "flujo/identificacion.h"

class Biblioteca;
class Proceso;

/// Poner nombres a las voces. Se puede dejar a medias en una reunión, mirar otra y volver: lo escrito sigue ahí hasta
/// que se guarda, se descarta o se cierra la ventana.
class Identificacion : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("La crea la aplicación")
    Q_PROPERTY(bool abierta READ abierta NOTIFY cambio)
    Q_PROPERTY(int cuantas READ cuantas NOTIFY cambio)
    Q_PROPERTY(QVariantList voces READ voces NOTIFY cambio)
    Q_PROPERTY(int sonando READ sonando NOTIFY cambio)
    Q_PROPERTY(bool guardada READ guardada NOTIFY cambio)
    Q_PROPERTY(QString avisoTildes READ avisoTildes NOTIFY cambio)
    Q_PROPERTY(QString problema READ problema NOTIFY cambio)
    Q_PROPERTY(bool trabajando READ trabajando NOTIFY cambio)

public:
    explicit Identificacion(taqui::audio::Reproductor::Salida salida, QObject* parent = nullptr);

    bool abierta() const { return actual() != nullptr; }  ///< en la reunión que se está mirando
    int cuantas() const;
    QVariantList voces() const;
    int sonando() const { return sonando_; }  ///< qué voz se escucha, o -1
    bool guardada() const;
    QString avisoTildes() const;
    QString problema() const;
    bool trabajando() const;  ///< guardando los de esta reunión, en otro hilo: tarda en una reunión larga

    /// Qué reunión se está mirando.
    void mirar(const QString& reunion);
    /// Empieza a pedir los nombres de una reunión, o sigue donde se había dejado.
    Q_INVOKABLE void pedir(const QString& reunion);
    /// Como `pedir`, solo si tiene voces y todavía no se guardó nada.
    void pedirSiFaltan(const QString& reunion);
    Q_INVOKABLE void escribir(int voz, const QString& nombre);
    /// Escucha el fragmento de esa voz; si ya sonaba, lo corta.
    Q_INVOKABLE void escuchar(int voz);
    Q_INVOKABLE void otro(int voz);
    Q_INVOKABLE void guardar();
    Q_INVOKABLE void seguirSinNombres();
    /// Cierra sin escribir nada y olvida lo tipeado.
    Q_INVOKABLE void volver();
    /// Olvida todo lo que haya quedado a medias.
    Q_INVOKABLE void olvidar();
    /// Corta el fragmento que esté sonando.
    Q_INVOKABLE void callar();

signals:
    void cambio();
    void guardado(const QString& reunion);

private:
    struct Sesion {
        taqui::flujo::ParaNombrar datos;
        std::vector<QString> escritos;  ///< por voz, en el orden de `datos.voces`
        std::vector<std::size_t> cual;  ///< el fragmento que se mira de cada una, desde 1
        bool avisadas = false;          ///< ya se avisó que hay nombres que difieren solo en tildes
        bool guardando = false;         ///< mientras tanto no se cambia nada
        QString aviso, problema;
    };
    const Sesion* actual() const;
    Sesion* actual();
    bool abrir(const QString& reunion, bool soloSiFaltan);
    bool existe(int voz) const;
    void tocar(int voz);
    void cerrar(const QString& reunion);
    /// Escribe los nombres (o que se sigue sin ellos) sin trabar la ventana.
    void escribirAparte(std::optional<std::map<std::string, std::string>> nombres,
                        std::map<std::string, std::size_t> fragmento, const QString& queFallo);
    std::map<std::string, std::string> escritos(const Sesion& sesion) const;

    std::map<QString, Sesion> abiertas_;
    QString mirando_;
    taqui::audio::Reproductor reproductor_;
    QTimer reloj_;
    int sonando_ = -1;
    QThreadPool hilos_;
};

/// Que siga a la reunión elegida, se abra sola al terminar de procesar y la biblioteca vuelva a leer lo guardado.
void conectar(Identificacion& identificacion, Biblioteca& biblioteca, Proceso& proceso);
