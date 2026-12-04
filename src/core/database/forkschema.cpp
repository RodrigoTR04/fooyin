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
#include "trackdatabase.h"

#include <utils/database/dbconnectionprovider.h>
#include <utils/database/dbquery.h>
#include <utils/database/dbtransaction.h>

#include <QLoggingCategory>

#include <algorithm>
#include <array>

Q_LOGGING_CATEGORY(FORK_SCHEMA, "fy.db")

using namespace Qt::StringLiterals;

constexpr auto KeyPrefix = "Fork";
// The last main schema revision before the fork's revisions were split out of dbschema.xml
constexpr auto LegacyBaseVersion = 23;
constexpr auto LegacyLastVersion = 27;

// The main schema version keys, as stored by DbSchema
constexpr std::array MainVersionKeys{"SchemaVersion", "LastSchemaVersion", "MinCompatVersion"};
// Where the main schema versions are copied to once the fork schema is up to date. Builds from before the split don't
// know about these, so they're left behind if one of those builds upgrades the main schema.
constexpr auto RecordedPrefix = "ForkMain";

namespace {
int storedVersion(const Fooyin::SettingsDatabase& settings, const QString& key)
{
    bool isInt{false};
    const int version = settings.value(key).toInt(&isInt);
    return isInt ? version : -1;
}

QString recordedKey(const char* key)
{
    return QString::fromLatin1(RecordedPrefix) + QString::fromLatin1(key);
}

bool hasPlayHistoryTable(const QSqlDatabase& db)
{
    Fooyin::DbQuery query{db, u"SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'PlayHistory';"_s};
    return query.exec() && query.next();
}

bool splitLegacyRevisions(const Fooyin::DbConnectionProvider& dbProvider, const Fooyin::SettingsDatabase& settings)
{
    const int version = storedVersion(settings, u"SchemaVersion"_s);
    if(version <= LegacyBaseVersion || version > LegacyLastVersion || !hasPlayHistoryTable(dbProvider.db())) {
        return true;
    }

    const int forkVersion = version - LegacyBaseVersion;
    qCInfo(FORK_SCHEMA) << "Moving fork DB schema revisions" << LegacyBaseVersion + 1 << "to" << version
                        << "to fork schema version" << forkVersion;

    const QString prefix = QString::fromLatin1(KeyPrefix);

    Fooyin::DbTransaction transaction{dbProvider.db()};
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

bool undoLegacyUpgrade(const Fooyin::DbConnectionProvider& dbProvider, const Fooyin::SettingsDatabase& settings,
                       int mainVersion)
{
    const int version  = storedVersion(settings, u"SchemaVersion"_s);
    const int recorded = storedVersion(settings, recordedKey("SchemaVersion"));

    // A build from before the split saw the main schema below its revision 27 and applied its own fork revisions on
    // top, which only add what's already there. It can't have been a build that knows about the split, as that would
    // have recorded the new version.
    if(recorded < 0 || version <= recorded || version > LegacyLastVersion || version <= mainVersion) {
        return true;
    }

    qCWarning(FORK_SCHEMA) << "DB schema version" << version << "was set by a build from before the fork schema split,"
                           << "restoring version" << recorded;

    Fooyin::DbTransaction transaction{dbProvider.db()};
    if(!transaction) {
        return false;
    }

    for(const char* key : MainVersionKeys) {
        const int recordedValue = storedVersion(settings, recordedKey(key));
        if(recordedValue < 0 || !settings.set(QString::fromLatin1(key), recordedValue)) {
            transaction.rollback();
            return false;
        }
    }

    // The main upgrade only rebuilds the views when the version changes, and these are the older build's
    Fooyin::TrackDatabase::dropViews(dbProvider.db());
    Fooyin::TrackDatabase::insertViews(dbProvider.db());

    return transaction.commit();
}

bool recordMainVersions(const Fooyin::SettingsDatabase& settings)
{
    return std::ranges::all_of(MainVersionKeys, [&settings](const char* key) {
        const int value = storedVersion(settings, QString::fromLatin1(key));
        return value >= 0 && settings.set(recordedKey(key), value);
    });
}
} // namespace

namespace Fooyin::ForkSchema {
bool prepareDatabase(const DbConnectionProvider& dbProvider, int mainVersion)
{
    SettingsDatabase settings;
    settings.initialise(dbProvider);

    if(storedVersion(settings, QString::fromLatin1(KeyPrefix) + u"SchemaVersion"_s) < 0) {
        return splitLegacyRevisions(dbProvider, settings);
    }
    return undoLegacyUpgrade(dbProvider, settings, mainVersion);
}

DbSchema::UpgradeResult upgradeDatabase(const DbConnectionProvider& dbProvider, int targetVersion)
{
    DbSchema schema{dbProvider, QString::fromLatin1(KeyPrefix)};
    const auto result = schema.upgradeDatabase(targetVersion, u"://forkschema.xml"_s);

    if(result == DbSchema::UpgradeResult::Success || result == DbSchema::UpgradeResult::IsCurrent
       || result == DbSchema::UpgradeResult::BackwardsCompatible) {
        SettingsDatabase settings;
        settings.initialise(dbProvider);
        if(!recordMainVersions(settings)) {
            qCWarning(FORK_SCHEMA) << "Unable to record the main DB schema versions";
        }
    }

    return result;
}
} // namespace Fooyin::ForkSchema
