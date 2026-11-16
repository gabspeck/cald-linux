#include <QTest>

#include "version.h"

class SkeletonTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void applicationId()
    {
        QCOMPARE(cald::applicationId(), QStringLiteral("io.gabriels.cald3"));
    }
};

QTEST_GUILESS_MAIN(SkeletonTest)
#include "tst_skeleton.moc"
