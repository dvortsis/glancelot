#pragma once
// LOCALE: dates, times, numbers and sizes of files in the system's format. Header-only. In QML, Qt.locale() does the same.
#include <QDate>
#include <QLocale>
#include <QString>
#include <QTime>
#include <algorithm>

namespace glancelot {
// "1.5 MB", of 1024 kB each, as the file managers of Windows show it. The same everywhere in the app.
inline QString sizeText(qint64 bytes) { return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat); }

// "2026:05:01 14:03:22", as a camera writes it, or with "-" and "T". The seconds stay, because photos of a series differ in them, and
// the year has its four digits, because old photos are scanned too. A text that is no date stays as it is.
inline QString cameraDateText(const QString& written) {
    const QDate date = QDate::fromString(written.left(10).replace(u':', u'-'), Qt::ISODate);
    const QTime time = QTime::fromString(written.mid(11, 8), QStringLiteral("HH:mm:ss"));
    if (!date.isValid()) return written;
    const QLocale locale;
    QString days = locale.dateFormat(QLocale::ShortFormat), hours = locale.timeFormat(QLocale::ShortFormat);
    if (!days.contains(QLatin1StringView("yyyy"))) days.replace(QLatin1StringView("yy"), QLatin1StringView("yyyy"));
    if (!time.isValid()) { // the day alone, or with what stands there instead
        const QString rest = written.mid(10).trimmed();
        return locale.toString(date, days) + (std::any_of(rest.begin(), rest.end(), [](QChar c) { return c.isDigit(); }) ? u' ' + rest : QString());
    }
    if (const auto at = hours.indexOf(QLatin1StringView("mm")); at > 0 && !hours.contains(QLatin1StringView("ss"))) hours.insert(at + 2, hours.sliced(at - 1, 1) + QLatin1StringView("ss"));
    return locale.toString(date, days) + u' ' + locale.toString(time, hours) + written.mid(19);
}
} // namespace glancelot
