#ifndef OBJECTEDITOR_DMEDATADIR_H
#define OBJECTEDITOR_DMEDATADIR_H

#include <QCoreApplication>
#include <QDir>
#include <QString>

namespace ObjectEditor {

inline QString dmeDataDir()
{
#ifdef DME_DATA_DIR
    return QStringLiteral(DME_DATA_DIR);
#else
    return QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("data"));
#endif
}

} // namespace ObjectEditor

#endif
