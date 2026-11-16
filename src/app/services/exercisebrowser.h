#pragma once

#include <QAbstractListModel>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include "exercises.h"

class ExerciseBrowser : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged FINAL)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY documentChanged FINAL)
    Q_PROPERTY(QString title READ title NOTIFY documentChanged FINAL)
    Q_PROPERTY(QUrl document READ document NOTIFY documentChanged FINAL)
    Q_PROPERTY(bool picture READ isPicture NOTIFY documentChanged FINAL)
    Q_PROPERTY(bool moreAvailable READ moreAvailable NOTIFY documentChanged FINAL)
    Q_PROPERTY(QString answers READ answers NOTIFY stateChanged FINAL)
    Q_PROPERTY(int correct READ correct NOTIFY stateChanged FINAL)
    Q_PROPERTY(int wrong READ wrong NOTIFY stateChanged FINAL)
    Q_PROPERTY(int unanswered READ unanswered NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool selected READ selected NOTIFY stateChanged FINAL)

public:
    enum Role { TitleRole = Qt::UserRole + 1, SectionRole };
    explicit ExerciseBrowser(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool isReady() const { return m_loaded; }
    QString errorMessage() const { return m_error; }
    int currentRow() const { return m_current; }
    QString title() const;
    QUrl document() const { return m_url; }
    bool isPicture() const;
    bool moreAvailable() const { return m_pages.size() > 1; }
    QString answers() const;
    int correct() const { return m_correct; }
    int wrong() const { return m_wrong; }
    int unanswered() const { return m_unanswered; }
    bool selected() const { return m_selected; }
    QStringList pages(int row) const;
    Q_INVOKABLE void load();
    // -1 selects a random initial page, following ex_standard.js.
    Q_INVOKABLE void open(int row, int page = -1);
    Q_INVOKABLE void more();
    Q_INVOKABLE void close();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void acceptState(const QString &json);
    Q_INVOKABLE void reportMessage(const QString &message);
    Q_INVOKABLE void reportConsole(int level, const QString &message);
    Q_INVOKABLE QString readinessScript() const;

Q_SIGNALS:
    void readyChanged();
    void documentChanged();
    void stateChanged();
    void reloadRequested();

private:
    void show();
    std::vector<cald::Exercise> m_catalog;
    QHash<QString, int> m_counts;
    QStringList m_pages;
    QUrl m_url;
    QString m_error;
    int m_current = -1;
    int m_position = 0;
    int m_correct = 0;
    int m_wrong = 0;
    int m_unanswered = 1;
    bool m_selected = false;
    bool m_loaded = false;
    bool m_loading = false;
    quint64 m_generation = 0;
};
