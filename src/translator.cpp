#include "translator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>

namespace {

// One registry code on the first line; anything else, or no file, is English.
QString readLanguage(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return "en";
    const QString code = QString::fromUtf8(file.readLine()).trimmed();
    static const QRegularExpression valid("^[a-z]{2,3}(-[A-Za-z]{2})?$");
    return valid.match(code).hasMatch() ? code : "en";
}

} // namespace

Translator::Translator(const QString &languageFile, const QString &catalogDirectory, QObject *parent)
    : QTranslator(parent),
      m_languageFile(languageFile.isEmpty() ? QDir::homePath() + "/.config/omarchy/language" : languageFile),
      m_catalogDirectory(catalogDirectory) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_debounce, &QTimer::timeout, this, &Translator::reload);
    reload();
}

QString Translator::translate(const char *, const char *sourceText, const char *, int) const {
    // A null string tells Qt there is no translation, so it shows the English.
    return m_strings.value(QString::fromUtf8(sourceText));
}

void Translator::reload() {
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // omarchy-language replaces the file, which drops it from the watch, and a
    // first pick creates it, and maybe its directory; watch the nearest
    // existing directory too and re-arm every time.
    QString directory = QFileInfo(m_languageFile).absolutePath();
    while (!QFileInfo::exists(directory) && directory != "/")
        directory = QFileInfo(directory).absolutePath();
    m_watcher.addPath(directory);
    if (QFileInfo::exists(m_languageFile))
        m_watcher.addPath(m_languageFile);

    // Catalogs are compiled in, so only a different language needs a reload.
    const QString language = readLanguage(m_languageFile);
    if (language == m_language)
        return;
    m_language = language;

    // The base language, then the regional file over it (pt, then pt-BR). A
    // string in neither shows as its English source, so en.json, which is
    // there for translators, isn't compiled in.
    m_strings.clear();
    QStringList codes{language.section('-', 0, 0), language};
    codes.removeDuplicates();
    for (const QString &code : codes) {
        QFile catalog(m_catalogDirectory + "/" + code + ".json");
        if (!catalog.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject object = QJsonDocument::fromJson(catalog.readAll()).object();
        for (auto it = object.begin(); it != object.end(); ++it)
            if (const QString text = it.value().toString(); !text.isEmpty())
                m_strings.insert(it.key(), text);
    }

    // Qt's own texts follow the language too, and right-to-left languages
    // mirror the window.
    const QLocale locale(language);
    QLocale::setDefault(locale);
    QGuiApplication::setLayoutDirection(locale.textDirection());
    emit changed();
}
