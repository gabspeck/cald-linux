#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

/*
 * The application's preferences for QML: the settings in cald3rc, saved as
 * soon as they change. (The generated KConfigXT class's properties are not
 * final, so QML could not compile bindings to them.)
 */
class Preferences : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int textSize READ textSize WRITE setTextSize NOTIFY changed FINAL)
    Q_PROPERTY(int colorScheme READ colorScheme WRITE setColorScheme NOTIFY changed FINAL)
    Q_PROPERTY(bool showMenuBar READ showMenuBar WRITE setShowMenuBar NOTIFY changed FINAL)
    Q_PROPERTY(int autoplay READ autoplay WRITE setAutoplay NOTIFY changed FINAL)
    Q_PROPERTY(bool showPhonetics READ showPhonetics WRITE setShowPhonetics NOTIFY changed FINAL)
    Q_PROPERTY(bool showUkSpeakers READ showUkSpeakers WRITE setShowUkSpeakers NOTIFY changed FINAL)
    Q_PROPERTY(bool showUsSpeakers READ showUsSpeakers WRITE setShowUsSpeakers NOTIFY changed FINAL)
    Q_PROPERTY(bool showMicrophones READ showMicrophones WRITE setShowMicrophones NOTIFY changed FINAL)
    Q_PROPERTY(bool showGrammar READ showGrammar WRITE setShowGrammar NOTIFY changed FINAL)
    Q_PROPERTY(bool showIrregularEndings READ showIrregularEndings WRITE setShowIrregularEndings NOTIFY changed FINAL)
    Q_PROPERTY(bool showSmart READ showSmart WRITE setShowSmart NOTIFY changed FINAL)
    Q_PROPERTY(bool showOtherButtons READ showOtherButtons WRITE setShowOtherButtons NOTIFY changed FINAL)
    Q_PROPERTY(QString corpusFolder READ corpusFolder NOTIFY changed FINAL)
    // The text scale of textSize: 0.9, 1.0 or 1.25 (the original's three sizes).
    Q_PROPERTY(qreal textScale READ textScale NOTIFY changed FINAL)

public:
    explicit Preferences(QObject *parent = nullptr);

    static qreal scaleFor(int textSize);

    int textSize() const;
    void setTextSize(int size);
    qreal textScale() const
    {
        return scaleFor(textSize());
    }
    int colorScheme() const;
    void setColorScheme(int scheme);
    bool showMenuBar() const;
    void setShowMenuBar(bool show);
    int autoplay() const;
    void setAutoplay(int autoplay);
    bool showPhonetics() const;
    void setShowPhonetics(bool show);
    bool showUkSpeakers() const;
    void setShowUkSpeakers(bool show);
    bool showUsSpeakers() const;
    void setShowUsSpeakers(bool show);
    bool showMicrophones() const;
    void setShowMicrophones(bool show);
    bool showGrammar() const;
    void setShowGrammar(bool show);
    bool showIrregularEndings() const;
    void setShowIrregularEndings(bool show);
    bool showSmart() const;
    void setShowSmart(bool show);
    bool showOtherButtons() const;
    void setShowOtherButtons(bool show);
    QString corpusFolder() const;

    // Restores every preference to its default.
    Q_INVOKABLE void restoreDefaults();

Q_SIGNALS:
    void changed();
};
