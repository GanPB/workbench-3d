#include <QCoreApplication>
#include <QTranslator>

#include <cstdio>
#include <memory>

#include "ui/Language.h"

namespace {

int failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::printf("language_test: FAILED %s\n", what);
    ++failures;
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

    if (failures) {
        std::printf("language_test: %d failures\n", failures);
        return 1;
    }
    std::printf("language_test: PASS\n");
    return 0;
}
