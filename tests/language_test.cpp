#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTranslator>

#include <cstdio>
#include <memory>

#include "ui/Language.h"

namespace {

int failures = 0;

void checkFailed(const char* what, const char* file, int line)
{
    std::printf("language_test: FAILED %s (%s:%d)\n", what, file, line);
    ++failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

// --- Coverage of the Spanish table against the source -------------------------

/// Reads one or more adjacent C++ string literals at `pos`, joining them the
/// way the compiler does. Advances `pos` past them. Returns false when there is
/// no literal there.
bool readLiteralSequence(const QString& text, int& pos, QString& value)
{
    const int n = text.size();
    bool any = false;
    while (true) {
        while (pos < n && text[pos].isSpace()) ++pos;
        if (pos >= n || text[pos] != QLatin1Char('"')) break;
        ++pos;
        while (pos < n && text[pos] != QLatin1Char('"')) {
            const QChar c = text[pos];
            if (c == QLatin1Char('\\') && pos + 1 < n) {
                const QChar escape = text[pos + 1];
                switch (escape.unicode()) {
                case 'n': value += QLatin1Char('\n'); pos += 2; break;
                case 't': value += QLatin1Char('\t'); pos += 2; break;
                case 'r': value += QLatin1Char('\r'); pos += 2; break;
                case '"': value += QLatin1Char('"'); pos += 2; break;
                case '\\': value += QLatin1Char('\\'); pos += 2; break;
                case 'u': {
                    if (pos + 5 < n) {
                        bool ok = false;
                        const uint code = text.mid(pos + 2, 4).toUInt(&ok, 16);
                        if (ok) {
                            value += QChar(code);
                            pos += 6;
                            break;
                        }
                    }
                    value += escape;
                    pos += 2;
                    break;
                }
                default: value += escape; pos += 2; break;
                }
            } else {
                value += c;
                ++pos;
            }
        }
        if (pos >= n) return false;
        ++pos;
        any = true;
    }
    return any;
}

/// Strings that must stay untranslated: the product name, bare keyboard
/// shortcuts, symbols and number-only templates.
bool nonTranslatable(const QString& source)
{
    static const QSet<QString> fixed = {
        QStringLiteral("Workbench 3D"),
        QStringLiteral("2D"),
        QStringLiteral("3D"),
        QStringLiteral("°"),
        QStringLiteral("—"),
        QStringLiteral("ID"),
        QStringLiteral("%1 (%2)"),
        QStringLiteral("%1 (1 m = %2)"),
        QStringLiteral("%1 min"),
        QStringLiteral("%1 × %2 (%3)"),
        QStringLiteral("%1%2 — Workbench 3D"),
    };
    if (fixed.contains(source)) return true;
    static const QRegularExpression shortcut(QStringLiteral("^Ctrl(\\+Shift)?\\+[A-Z0-9]$"));
    return shortcut.match(source).hasMatch();
}

struct SourceScan {
    QMap<QString, QString> firstFile;
};

/// Every literal passed to `tr()` or `translate(context, ...)` in `src/`,
/// skipping the vendored third-party code.
SourceScan scanSource(const QString& root)
{
    SourceScan scan;
    static const QRegularExpression call(QStringLiteral("\\b(translate|tr)\\s*\\("));
    QDirIterator it(root, {QStringLiteral("*.cpp"), QStringLiteral("*.h")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.contains(QStringLiteral("/third_party/")) ||
            path.contains(QStringLiteral("\\third_party\\")))
            continue;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) continue;
        const QString text = QString::fromUtf8(file.readAll());
        const QString relative = QDir(root).relativeFilePath(path);
        auto matches = call.globalMatch(text);
        while (matches.hasNext()) {
            const auto match = matches.next();
            int pos = static_cast<int>(match.capturedEnd());
            QString source;
            if (match.captured(1) == QLatin1String("tr")) {
                if (!readLiteralSequence(text, pos, source)) continue;
            } else {
                QString context;
                if (!readLiteralSequence(text, pos, context)) continue;
                while (pos < text.size() && text[pos].isSpace()) ++pos;
                if (pos >= text.size() || text[pos] != QLatin1Char(',')) continue;
                ++pos;
                if (!readLiteralSequence(text, pos, source)) continue;
            }
            while (pos < text.size() && text[pos].isSpace()) ++pos;
            if (pos >= text.size() || text[pos] != QLatin1Char(')')) continue;
            if (!scan.firstFile.contains(source)) scan.firstFile.insert(source, relative);
        }
    }
    return scan;
}

/// Counts the keys of the main table and collects the context table's sources.
void readSpanishTable(const QString& path, QMap<QString, int>& keyCounts,
                      QSet<QString>& contextKeys)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return;
    const QString text = QString::fromUtf8(file.readAll());
    const int mainStart = text.indexOf(QStringLiteral("const Entry kSpanish[] = {"));
    const int contextStart = text.indexOf(QStringLiteral("const ContextEntry kSpanishInContext[] = {"));
    if (mainStart < 0 || contextStart < 0) return;
    static const QRegularExpression entryStart(QStringLiteral("\\{\\s*\""));

    {
        const QString region = text.mid(mainStart, contextStart - mainStart);
        auto matches = entryStart.globalMatch(region);
        while (matches.hasNext()) {
            const auto match = matches.next();
            int pos = static_cast<int>(match.capturedEnd()) - 1;
            QString key;
            if (!readLiteralSequence(region, pos, key)) continue;
            ++keyCounts[key];
        }
    }
    {
        const int contextEnd = text.indexOf(QStringLiteral("};"), contextStart);
        const QString region = text.mid(contextStart, contextEnd - contextStart);
        auto matches = entryStart.globalMatch(region);
        while (matches.hasNext()) {
            const auto match = matches.next();
            int pos = static_cast<int>(match.capturedEnd()) - 1;
            QString context;
            if (!readLiteralSequence(region, pos, context)) continue;
            while (pos < region.size() && region[pos].isSpace()) ++pos;
            if (pos >= region.size() || region[pos] != QLatin1Char(',')) continue;
            ++pos;
            QString source;
            if (!readLiteralSequence(region, pos, source)) continue;
            contextKeys.insert(source);
        }
    }
}

}  // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);

    // A stored key round-trips, and an unknown or empty key reads as English, so
    // a settings file written before the language existed still starts.
    check(wb::languageFromKey(QStringLiteral("es")) == wb::Language::Spanish, "es is Spanish");
    check(wb::languageFromKey(QStringLiteral("en")) == wb::Language::English, "en is English");
    check(wb::languageFromKey(QStringLiteral("fr")) == wb::Language::English,
          "an unknown key is English");
    check(wb::languageFromKey(QString()) == wb::Language::English, "no key is English");
    check(wb::languageKey(wb::Language::Spanish) == QStringLiteral("es"), "Spanish key");

    // English is the source text, so it needs no translator at all.
    check(wb::createTranslator(wb::Language::English) == nullptr,
          "English has no translator");

    std::unique_ptr<QTranslator> spanish(wb::createTranslator(wb::Language::Spanish));
    check(spanish != nullptr, "Spanish has a translator");
    if (spanish) {
        check(spanish->translate("MainWindow", "&File") == QStringLiteral("&Archivo"),
              "a menu translates");
        check(spanish->translate("Viewport", "Push/Pull") == QStringLiteral("Empujar/Tirar"),
              "a tool translates");
        // A string the table does not carry has to come back empty, which is what
        // makes Qt keep the source: a partial table never blanks a label.
        check(spanish->translate("MainWindow", "Workbench 3D").isEmpty(),
              "the product name falls back");
        check(spanish->translate("MainWindow", "A string added after the table").isEmpty(),
              "an unknown string falls back");
    }

    // A reworded guide sentence must keep its Spanish: the table is keyed by the
    // English text exactly as it is written in the code.
    check(wb::spanishText("ToolGuideDialog",
                          QStringLiteral("Pick a tool or window to see its gesture and settings. "
                                         "Shortcuts follow Settings → Preferences → Key bindings."),
                          -1) == QStringLiteral("Elige una herramienta o una ventana para ver su gesto y "
                                                "sus ajustes. Los atajos vienen de Ajustes → Preferencias → "
                                                "Atajos."),
          "the guide's introduction translates");

    // Counts: Spanish inflects at one, and the number takes the `%n` place.
    check(wb::spanishText("Viewport", QStringLiteral("Grouped %n face(s)."), 1) ==
              QStringLiteral("Se agrupó 1 cara."),
          "the singular form");
    check(wb::spanishText("Viewport", QStringLiteral("Grouped %n face(s)."), 4) ==
              QStringLiteral("Se agruparon 4 caras."),
          "the plural form");

    // The table never eats a placeholder: the callers still substitute them.
    check(wb::spanishText("Viewport", QStringLiteral("Saved %1"), -1)
              .contains(QStringLiteral("%1")),
          "a placeholder survives");

    // The few strings whose English means two things are keyed by context: the
    // parallel snap and the parallel projection do not read the same in Spanish.
    check(wb::spanishText("Viewport", QStringLiteral("Parallel"), -1) ==
              QStringLiteral("En paralelo"),
          "the snap reads as a state");
    check(wb::spanishText("MainWindow", QStringLiteral("Parallel"), -1) ==
              QStringLiteral("Paralela"),
          "the projection reads as a view");

    // A tool prompt arrives in English with its arguments formatted, so the
    // tool's own name translates and the args fill the placeholders in order.
    check(spanish->translate("Viewport", "%1: click the centre") ==
              QStringLiteral("%1: haz clic en el centro"),
          "a prompt template translates");

    // Installing replaces the previous translation, and uninstalling it restores
    // the source, which is what main() and the test do.
    wb::installLanguage(wb::Language::Spanish);
    check(wb::installedLanguage() == wb::Language::Spanish, "Spanish is installed");
    check(QCoreApplication::translate("MainWindow", "&File") == QStringLiteral("&Archivo"),
          "the installed translator is used");
    wb::installLanguage(wb::Language::English);
    check(wb::installedLanguage() == wb::Language::English, "English is installed");
    check(QCoreApplication::translate("MainWindow", "&File") == QStringLiteral("&File"),
          "English needs no translation");

    // The table must cover every string the interface asks to translate, and
    // no key may appear twice: QHash keeps the last one, hiding the earlier.
    const QString sourceDir = QStringLiteral(WORKBENCH_SOURCE_DIR "/src");
    const SourceScan scan = scanSource(sourceDir);
    QMap<QString, int> keyCounts;
    QSet<QString> contextKeys;
    readSpanishTable(sourceDir + QStringLiteral("/ui/SpanishText.cpp"), keyCounts, contextKeys);
    check(!scan.firstFile.isEmpty(), "the source scan found tr() strings");
    check(!keyCounts.isEmpty(), "the Spanish table was read");

    QStringList missing;
    for (auto it = scan.firstFile.constBegin(); it != scan.firstFile.constEnd(); ++it) {
        if (keyCounts.contains(it.key()) || contextKeys.contains(it.key())) continue;
        if (nonTranslatable(it.key())) continue;
        missing << it.key() + QStringLiteral("  [") + it.value() + QLatin1Char(']');
    }
    for (const QString& entry : missing) {
    std::printf("language_test: missing Spanish entry: %s\n", entry.toUtf8().constData());
    }
    check(missing.isEmpty(), "every tr() string has a Spanish entry");

    QStringList duplicates;
    for (auto it = keyCounts.constBegin(); it != keyCounts.constEnd(); ++it) {
        if (it.value() > 1) duplicates << it.key() + QStringLiteral(" ×") + QString::number(it.value());
    }
    for (const QString& entry : duplicates) {
    std::printf("language_test: duplicate Spanish key: %s\n", entry.toUtf8().constData());
    }
    check(duplicates.isEmpty(), "no Spanish key appears twice");

    if (failures) {
    std::printf("language_test: %d failures\n", failures);
        return 1;
    }
    std::printf("language_test: PASS\n");
    return 0;
}
