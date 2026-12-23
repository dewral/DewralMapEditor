#ifndef PROFILEFILE_H
#define PROFILEFILE_H

#include <QDir>
#include <QString>

/** Shared handling of the brush, tileset and creature files of a client profile. */
namespace ProfileFile {

inline QString unreadableError(const QString &path, const QString &reason)
{
    return QStringLiteral("%1 could not be read (%2). Repair or remove it and reload the profile; "
                          "saving is disabled to keep its contents.")
        .arg(QDir::toNativeSeparators(path), reason);
}

} // namespace ProfileFile

#endif
