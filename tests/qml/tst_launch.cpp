#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "application.h"
#include "cald3settings.h"
#include "dictionary.h"
#include "fixtures.h"
#include "oed2fixtures.h"

// Which dictionaries open at launch, and which is active: --oed and
// CALD_OED make OED2 active for the run; otherwise the saved choice, with a
// fallback and a notice when the saved one cannot be reached.
class LaunchTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_disc;

    void reset()
    {
        qunsetenv("CALD_OED");
        qunsetenv("CALD_CORPUS");
        Settings::setCorpusFolder(QString());
        Settings::setOedSource(QString());
        Settings::setActiveDictionary(Settings::EnumActiveDictionary::Cald3);
        Settings::self()->save();
    }

    static QString corpus()
    {
        return qEnvironmentVariable("CALD_TEST_CORPUS");
    }

private Q_SLOTS:
    void initTestCase()
    {
        m_disc = m_dir.filePath(QStringLiteral("OED2.DAT"));
        fixtures::write(m_disc, oed2fixtures::dataFile(oed2fixtures::sgmlText("<e><hg><hw>alpha</hw></hg> <s4>First.</s4></e>")));
    }

    void init()
    {
        reset();
    }

    void oedOptionMakesOedActive()
    {
        Dictionary dictionary(nullptr);
        cald::app::openDictionaries(dictionary, corpus(), m_disc);
        QVERIFY(dictionary.hasOed());
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Oed2);
        QCOMPARE(dictionary.hasCald(), !corpus().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(dictionary.isReady(), 30000);
        QCOMPARE(dictionary.activeName(), QStringLiteral("OED2"));
        // Remembered once open.
        QCOMPARE(Settings::oedSource(), QFileInfo(m_disc).canonicalFilePath());
        QVERIFY(dictionary.notice().isEmpty());
    }

    void environmentMakesOedActive()
    {
        qputenv("CALD_OED", m_disc.toLocal8Bit());
        Dictionary dictionary(nullptr);
        cald::app::openDictionaries(dictionary, corpus(), QString());
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Oed2);
        QVERIFY(dictionary.hasOed());
    }

    void savedSourcesAreUsedOtherwise()
    {
        Settings::setCorpusFolder(corpus());
        Settings::setOedSource(m_disc);
        Settings::setActiveDictionary(Settings::EnumActiveDictionary::Oed2);
        Settings::self()->save();
        {
            Dictionary dictionary(nullptr);
            cald::app::openDictionaries(dictionary, QString(), QString());
            QVERIFY(dictionary.hasOed());
            QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Oed2);
        }
        if (corpus().isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS to check launches with both dictionaries");
        }
        // CALD3 saved as active: it opens active, OED2 configured beside it.
        Settings::setActiveDictionary(Settings::EnumActiveDictionary::Cald3);
        Settings::self()->save();
        Dictionary dictionary(nullptr);
        cald::app::openDictionaries(dictionary, QString(), QString());
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Cald3);
        QVERIFY(dictionary.hasOed());
        QVERIFY(dictionary.canSwitch());
    }

    void unreachableActiveSourceFallsBackWithANotice()
    {
        if (corpus().isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS to check the fallback to CALD3");
        }
        const QString moved = m_dir.filePath(QStringLiteral("unmounted/OED2.DAT"));
        Settings::setCorpusFolder(corpus());
        Settings::setOedSource(moved);
        Settings::setActiveDictionary(Settings::EnumActiveDictionary::Oed2);
        Settings::self()->save();
        Dictionary dictionary(nullptr);
        cald::app::openDictionaries(dictionary, QString(), QString());
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Cald3);
        QVERIFY(!dictionary.hasOed());
        QVERIFY(dictionary.notice().contains(moved));
    }

    void oedOnlyStartsWithOed()
    {
        Settings::setOedSource(m_disc);
        Settings::self()->save();
        Dictionary dictionary(nullptr);
        cald::app::openDictionaries(dictionary, QStringLiteral("/nonexistent/cald3"), QString());
        // An unusable --corpus folder is not opened; OED2 is.
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Oed2);
        QVERIFY(!dictionary.hasCald());
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_CACHE_HOME", (config.path() + QStringLiteral("/cache")).toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    QGuiApplication app(argc, argv);
    LaunchTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_launch.moc"
