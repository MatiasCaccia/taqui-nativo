// Cómo se le cuenta a la persona lo que pasa al procesar.
#pragma once

#include <QChar>
#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>
#include <QString>

#include <string>

/// Para completar «No se pudo …».
inline QString accionDe(const std::string& etapa) {
    if (etapa == "preparar") return QStringLiteral("preparar el audio");
    if (etapa == "voces") return QStringLiteral("separar las voces");
    if (etapa == "transcribir") return QStringLiteral("transcribir");
    if (etapa == "asociar") return QStringLiteral("juntar voces y texto");
    return QStringLiteral("procesar la reunión");
}

/// La primera línea del motivo, sin el encabezado técnico de la etapa que falló.
inline QString motivoDe(const QString& error) {
    static const QRegularExpression encabezado(QStringLiteral("^La etapa \\S+ terminó mal \\(código -?\\d+\\): "));
    QString motivo = error.trimmed();
    motivo.remove(encabezado);
    return motivo.section(QLatin1Char('\n'), 0, 0);
}

/// Para comparar nombres sin distinguir tildes ni mayúsculas.
inline QString sinTildes(const QString& nombre) {
    QString limpio;
    for (const QChar c : nombre.normalized(QString::NormalizationForm_D))
        if (c.category() != QChar::Mark_NonSpacing) limpio += c;
    return limpio.toCaseFolded();
}

/// Una carpeta que todavía no existe, dentro de `raiz`, para una reunión nueva.
inline QString reunionNueva(const QString& raiz) {
    const QString base = raiz + QStringLiteral("/reunion-") +
                         QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmm"));
    QString carpeta = base;
    for (int n = 2; QFileInfo::exists(carpeta); ++n) carpeta = base + QLatin1Char('-') + QString::number(n);
    return carpeta;
}
