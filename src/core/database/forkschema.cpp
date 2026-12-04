/*
 * Fooyin
 * Copyright © 2026, Luke Taylor <luket@pm.me>
 *
 * Fooyin is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Fooyin is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Fooyin.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "forkschema.h"

#include "settingsdatabase.h"

#include <utils/database/dbconnectionprovider.h>
#include <utils/database/dbquery.h>
#include <utils/database/dbtransaction.h>

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(FORK_SCHEMA, "fy.db")

using namespace Qt::StringLiterals;

constexpr auto KeyPrefix = "Fork";
// The last main schema revision before the fork's revisions were split out of dbschema.xml
constexpr auto LegacyBaseVersion = 23;
constexpr auto LegacyLastVersion = 27;

namespace {
int storedVersion(const Fooyin::SettingsDatabase& settings, const QString& key)
{
    bool isInt{false};
    const int version = settings.value(key).toInt(&isInt);
    return isInt ? version : -1;
}

bool hasPlayHistoryTable(const QSqlDatabase& db)
{
    Fooyin::DbQuery query{db, u"SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'PlayHistory';"_s};
    return query.exec() && query.next();
}
} // namespace

namespace Fooyin::ForkSchema {
bool splitLegacyRevisions(const DbConnectionProvider& dbProvider)
{
    SettingsDatabase settings;
    settings.initialise(dbProvider);

    const QString prefix = QString::fromLatin1(KeyPrefix);
    if(storedVersion(settings, prefix + u"SchemaVersion"_s) >= 0) {
        return true;
    }

    const int version = storedVersion(settings, u"SchemaVersion"_s);
    if(version <= LegacyBaseVersion || version > LegacyLastVersion || !hasPlayHistoryTable(dbProvider.db())) {
        return true;
    }

    const int forkVersion = version - LegacyBaseVersion;
    qCInfo(FORK_SCHEMA) << "Moving fork DB schema revisions" << LegacyBaseVersion + 1 << "to" << version
                        << "to fork schema version" << forkVersion;

    DbTransaction transaction{dbProvider.db()};
    if(!transaction) {
        return false;
    }

    const bool moved = settings.set(prefix + u"SchemaVersion"_s, forkVersion)
                    && settings.set(prefix + u"LastSchemaVersion"_s, forkVersion)
                    && settings.set(prefix + u"MinCompatVersion"_s, forkVersion)
                    && settings.set(u"SchemaVersion"_s, LegacyBaseVersion)
                    && settings.set(u"LastSchemaVersion"_s, LegacyBaseVersion)
                    && settings.set(u"MinCompatVersion"_s, LegacyBaseVersion);

    if(!moved) {
        transaction.rollback();
        return false;
    }

    return transaction.commit();
}

DbSchema::UpgradeResult upgradeDatabase(const DbConnectionProvider& dbProvider, int targetVersion)
{
    DbSchema schema{dbProvider, QString::fromLatin1(KeyPrefix)};
    return schema.upgradeDatabase(targetVersion, u"://forkschema.xml"_s);
}
} // namespace Fooyin::ForkSchema
