/*
 * SPDX-FileCopyrightText: 2008 Igor Trindade Oliveira <igor_trindade@yahoo.com.br>
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "shellscript.h"
#include "akonaditest_debug.h"
#include "config.h" //krazy:exclude=includes

#include <QCoreApplication>
#include <QFile>
#include <QHashIterator>

ShellScript::ShellScript()
{
}

void ShellScript::writeEnvironmentVariables()
{
    for (const auto &envvar : std::as_const(mEnvVars)) {
#ifdef Q_OS_WIN
        const auto tmpl = QStringLiteral(
            "$env:_old_%1=$env:%1\r\n"
            "$env:%1=\"%2\"\r\n");
#else
        const auto tmpl = QStringLiteral(
            "_old_%1=$%1\n"
            "_old_%1_set=${%1+x}\n"
            "%1=\"%2\"\n"
            "export %1\n");
#endif
        mScript += tmpl.arg(QString::fromLocal8Bit(envvar.first), QString::fromLocal8Bit(envvar.second).replace(QLatin1Char('"'), QStringLiteral("\\\"")));
    }

#ifdef Q_OS_WIN
    mScript += QStringLiteral("\r\n\r\n");
#else
    mScript += QStringLiteral("\n\n");
#endif
}

void ShellScript::writeShutdownFunction()
{
#ifdef Q_OS_WIN
    const auto tmpl = QStringLiteral(
        "Function shutdownTestEnvironment()\r\n"
        "{\r\n"
        "  qdbus %1 %2 %3\r\n"
        "%4"
        "}\r\n\r\n");
    const auto restoreTmpl = QStringLiteral("  $env:%1=$env:_old_%1\r\n");
#else
    const auto tmpl = QStringLiteral(
        "function shutdown-testenvironment()\n"
        "{\n"
        "  qdbus %1 %2 %3\n"
        "%4"
        "}\n\n");
    // Unset what was unset before: an empty value is not the same, e.g. for CFFIXED_USER_HOME
    const auto restoreTmpl = QStringLiteral(
        "  if [ -n \"$_old_%1_set\" ]; then %1=$_old_%1; export %1; else unset %1; fi\n");
#endif
    QString restore;
    for (const auto &envvar : std::as_const(mEnvVars)) {
        restore += restoreTmpl.arg(QString::fromLocal8Bit(envvar.first));
    }

    mScript += tmpl.arg(QStringLiteral("org.kde.Akonadi.Testrunner-%1").arg(qApp->applicationPid()),
                        QStringLiteral("/"),
                        QStringLiteral("org.kde.Akonadi.Testrunner.shutdown"),
                        restore);
}

void ShellScript::makeShellScript(const QString &fileName)
{
    qCDebug(AKONADITEST_LOG) << "Writing environment shell script to" << fileName;
    QFile file(fileName); // can user define the file name/location?

    if (file.open(QIODevice::WriteOnly)) {
        writeEnvironmentVariables();
        writeShutdownFunction();

        file.write(mScript.toLatin1());
        file.close();
    } else {
        qCritical() << "Failed to write" << fileName;
    }
}

void ShellScript::setEnvironmentVariables(const QList<ShellScript::EnvVar> &envVars)
{
    mEnvVars = envVars;
}
