#pragma once

#include <QString>

#include <stdexcept>

namespace cald {

// Missing or malformed corpus data. The message names the collection or file
// and, where one exists, the recovery action.
class CorpusError : public std::runtime_error
{
public:
    explicit CorpusError(const QString &message)
        : std::runtime_error(message.toStdString())
        , m_message(message)
    {
    }

    QString message() const
    {
        return m_message;
    }

private:
    QString m_message;
};

}
