#pragma once

#include <QMetaObject>
#include <QObject>
#include <QThreadPool>

#include <utility>

/// Corre `trabajo` en otro hilo y, cuando termina, `despues` con su resultado en el hilo de `duenio`. `hilos` va como
/// último miembro de `duenio`: así, al destruirse, espera lo que esté corriendo (un borrado no se corta al cerrar).
/// `trabajo` no toca `duenio`: se lleva copias de lo que necesita.
template <class Trabajo, class Despues>
void aparte(QThreadPool& hilos, QObject* duenio, Trabajo trabajo, Despues despues) {
    hilos.start([duenio, trabajo = std::move(trabajo), despues = std::move(despues)]() mutable {
        QMetaObject::invokeMethod(
            duenio, [despues = std::move(despues), resultado = trabajo()]() mutable { despues(resultado); },
            Qt::QueuedConnection);
    });
}
