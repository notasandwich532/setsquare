#include "Plugins.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <QVersionNumber>

#include <algorithm>

namespace plugins
{

Plugin read(const QString& path)
{
    const QFileInfo info(path);
    Plugin p;
    p.path = info.absoluteFilePath();
    p.name = info.completeBaseName();
    QFile file(path);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // The comment lines at its top (blank ones allowed, and a #! or coding line), up to its code.
        static const QRegularExpression field(QStringLiteral("^#\\s*([A-Za-z]+)\\s*:\\s*(.*?)\\s*$"));
        QTextStream in(&file);
        for (int n = 0; n < 40 && !in.atEnd(); ++n) {
            const QString line = in.readLine().trimmed();
            if (line.isEmpty()) {
                continue;
            }
            if (!line.startsWith(QLatin1Char('#'))) {
                break;
            }
            const QRegularExpressionMatch m = field.match(line);
            if (!m.hasMatch()) {
                continue;
            }
            const QString key = m.captured(1).toLower(), value = m.captured(2);
            if (key == QStringLiteral("name") && !value.isEmpty()) {
                p.name = value;
                p.hasHeader = true;
            }
            else if (key == QStringLiteral("description")) {
                p.description = value;
                p.hasHeader = true;
            }
            else if (key == QStringLiteral("menu")) {
                p.menu = value;
                p.hasHeader = true;
            }
            else if (key == QStringLiteral("version")) {
                p.version = value;
                p.hasHeader = true;
            }
            else if (key == QStringLiteral("icon") && !value.isEmpty()) {
                p.icon = info.dir().filePath(value);
                p.hasHeader = true;
            }
            else if (key == QStringLiteral("requires")) {
                p.needs = value;
                p.hasHeader = true;
            }
            else if (key == QStringLiteral("toolbar")) {
                p.toolbar = QStringList{"yes", "true", "1", "on"}.contains(value.toLower());
                p.hasHeader = true;
            }
        }
    }
    if (p.icon.isEmpty() || !QFileInfo::exists(p.icon)) {
        p.icon.clear();
        for (const char* ext : {".svg", ".png"}) {  // (one next to it, by the same name)
            const QString beside = info.dir().filePath(info.completeBaseName() + QLatin1String(ext));
            if (QFileInfo::exists(beside)) {
                p.icon = beside;
                break;
            }
        }
    }
    return p;
}

QString appVersion()
{
    return QStringLiteral(SETSQUARE_VERSION);
}

bool fits(const Plugin& plugin, QString* why)
{
    if (plugin.needs.isEmpty()) {
        return true;
    }
    const QVersionNumber needed = QVersionNumber::fromString(plugin.needs);
    if (needed.isNull() || QVersionNumber::fromString(appVersion()) >= needed) {
        return true;  // (one it can't read: not held against it)
    }
    if (why) {
        *why = QObject::tr("%1 needs Setsquare %2 or later (this is %3)")
                   .arg(plugin.name, plugin.needs, appVersion());
    }
    return false;
}

std::vector<Plugin> scan(const QString& folder)
{
    std::vector<Plugin> out;
    for (const QFileInfo& fi : QDir(folder).entryInfoList({QStringLiteral("*.py")}, QDir::Files, QDir::Name)) {
        out.push_back(read(fi.absoluteFilePath()));
    }
    std::ranges::stable_sort(out, [](const Plugin& a, const Plugin& b) {
        if (a.menu.compare(b.menu, Qt::CaseInsensitive) != 0) {
            return a.menu.compare(b.menu, Qt::CaseInsensitive) < 0;
        }
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QString install(const QString& path, const QString& folder, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return QString();
    };
    const QFileInfo source(path);
    if (!source.isFile() || source.suffix().toLower() != QStringLiteral("py")) {
        return fail(QObject::tr("A plugin is a Python (.py) file"));
    }
    if (QString why; !fits(read(path), &why)) {
        return fail(why);
    }
    if (!QDir().mkpath(folder)) {
        return fail(QObject::tr("Couldn't make the macros folder %1").arg(folder));
    }
    const QString target = QDir(folder).filePath(source.fileName());
    auto copy = [&](const QString& from, const QString& to) {
        if (QFileInfo(from).absoluteFilePath() == QFileInfo(to).absoluteFilePath()) {
            return true;  // (already there)
        }
        QFile::remove(to);
        return QFile::copy(from, to);
    };
    if (!copy(path, target)) {
        return fail(QObject::tr("Couldn't copy %1 into %2").arg(source.fileName(), folder));
    }
    const Plugin p = read(path);
    if (!p.icon.isEmpty()) {
        copy(p.icon, QDir(folder).filePath(QFileInfo(p.icon).fileName()));
    }
    return target;
}

}  // namespace plugins
