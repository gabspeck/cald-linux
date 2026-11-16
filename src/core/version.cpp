#include "version.h"

#include "cald3config.h"

namespace cald {

QString applicationId()
{
    return QStringLiteral(CALD3_APP_ID);
}

QString version()
{
    return QStringLiteral(CALD3_VERSION_STRING);
}

}
