#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

#include <atomic>
#include <thread>

#include "dictionary.h"
#include "lookupthread.h"

namespace {

// A dictionary with no index: enough to switch between.
class TestBackend final : public cald::DictionaryBackend
{
public:
    explicit TestBackend(cald::DictionaryKind kind)
        : m_kind(kind)
    {
    }
    cald::DictionaryKind kind() const override
    {
        return m_kind;
    }
    QString name() const override
    {
        return m_kind == cald::DictionaryKind::Oed2 ? QStringLiteral("OED2") : QStringLiteral("CALD3");
    }
    QString source() const override
    {
        return QStringLiteral("/test/") + name();
    }
    Capabilities capabilities() const override
    {
        return m_kind == cald::DictionaryKind::Oed2 ? Capabilities(Capability::FullText) : Capabilities(Capability::Thesaurus | Capability::Pictures);
    }
    cald::index::SearchCollection lookupCollection() const override
    {
        return cald::index::Dictionary;
    }
    std::unique_ptr<cald::EntryDocument> buildEntry(const QString &, const QString &, const cald::EntryStyle &, const cald::EntryOptions &,
                                                    bool) const override
    {
        return std::make_unique<cald::EntryDocument>();
    }
    bool hasEntry(const QString &) const override
    {
        return true;
    }
    QString entryLabel(const QString &entryId, const QString &) const override
    {
        return entryId;
    }

private:
    cald::DictionaryKind m_kind;
};

}

class DictionaryTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void switchesBetweenConfiguredDictionaries()
    {
        Dictionary dictionary(nullptr);
        QVERIFY(!dictionary.isReady());
        QCOMPARE(dictionary.state(), Dictionary::State::NoCorpus);
        dictionary.installBackend(std::make_shared<TestBackend>(cald::DictionaryKind::Cald3), true);
        QVERIFY(dictionary.isReady());
        QVERIFY(!dictionary.canSwitch());
        // Switching to a dictionary that is not configured does nothing.
        dictionary.switchDictionary();
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Cald3);

        dictionary.installBackend(std::make_shared<TestBackend>(cald::DictionaryKind::Oed2), false);
        QVERIFY(dictionary.canSwitch());
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Cald3);
        QVERIFY(dictionary.hasCapability(Dictionary::Thesaurus));
        QVERIFY(!dictionary.hasCapability(Dictionary::FullText));

        QSignalSpy active(&dictionary, &Dictionary::activeChanged);
        QSignalSpy corpus(&dictionary, &Dictionary::corpusChanged);
        const auto oed = dictionary.backend(Dictionary::Kind::Oed2);
        dictionary.switchDictionary();
        QCOMPARE(active.count(), 1);
        QCOMPARE(corpus.count(), 1); // the CALD3-only services lose their corpus
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Oed2);
        QCOMPARE(dictionary.activeName(), QStringLiteral("OED2"));
        QCOMPARE(dictionary.backend(), oed);
        QVERIFY(dictionary.hasCapability(Dictionary::FullText));
        QVERIFY(!dictionary.hasCapability(Dictionary::Thesaurus));
        QVERIFY(!dictionary.corpus());
        // The inactive dictionary stays open.
        QVERIFY(dictionary.backend(Dictionary::Kind::Cald3));

        dictionary.switchTo(Dictionary::Kind::Oed2);
        QCOMPARE(active.count(), 1);
        dictionary.switchDictionary();
        QCOMPARE(active.count(), 2);
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Cald3);
    }

    // A lookup job keeps the backend it started with, even when the
    // dictionary is switched and that backend replaced; its result is not
    // delivered after the switch.
    void jobsKeepTheirBackendAndAreDroppedOnSwitch()
    {
        Dictionary dictionary(nullptr);
        dictionary.installBackend(std::make_shared<TestBackend>(cald::DictionaryKind::Cald3), true);
        dictionary.installBackend(std::make_shared<TestBackend>(cald::DictionaryKind::Oed2), false);
        std::weak_ptr<const cald::DictionaryBackend> started = dictionary.backend();
        std::atomic<bool> running(false);
        std::atomic<bool> release(false);
        std::atomic<bool> aliveInside(false);
        bool delivered = false;
        dictionary.lookup().submit(cald::LookupThread::Search, [backend = dictionary.backend(), &running, &release, &aliveInside](const auto &) {
            running = true;
            while (!release) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            aliveInside = backend->name() == QStringLiteral("CALD3");
            return std::any(backend->name());
        }, [&delivered](std::any, std::exception_ptr) { delivered = true; });
        QTRY_VERIFY(running);
        dictionary.switchTo(Dictionary::Kind::Oed2);
        // The CALD3 backend is replaced too; the job still holds the old one.
        dictionary.installBackend(std::make_shared<TestBackend>(cald::DictionaryKind::Cald3), false);
        QVERIFY(!started.expired());
        release = true;
        QTRY_VERIFY(started.expired());
        QVERIFY(aliveInside);
        QTest::qWait(50);
        QVERIFY(!delivered);
    }

    void removingTheActiveSourceSwitchesToTheOther()
    {
        Dictionary dictionary(nullptr);
        dictionary.installBackend(std::make_shared<TestBackend>(cald::DictionaryKind::Cald3), true);
        dictionary.installBackend(std::make_shared<TestBackend>(cald::DictionaryKind::Oed2), false);
        QSignalSpy reopened(&dictionary, &Dictionary::sourceReopened);
        dictionary.removeSource(Dictionary::Kind::Cald3);
        QCOMPARE(reopened.count(), 1);
        QCOMPARE(dictionary.activeKind(), Dictionary::Kind::Oed2);
        QVERIFY(!dictionary.hasCald());
        QVERIFY(!dictionary.canSwitch());
        QVERIFY(dictionary.isReady());
    }
};

QTEST_MAIN(DictionaryTest)
#include "tst_dictionary.moc"
