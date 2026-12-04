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

#pragma once

#include "fycore_export.h"

#include "dbschema.h"

namespace Fooyin {
class DbConnectionProvider;

//! The tables this fork adds on top of fooyin, kept in forkschema.xml and versioned apart from dbschema.xml so
//! upstream schema revisions can be merged in without renumbering anything.
namespace ForkSchema {
constexpr auto CurrentVersion = 4;

//! Gets the database ready for the main schema upgrade to @p mainVersion. Must run before that upgrade.
//!
//! Builds from before the split kept the fork revisions in dbschema.xml as revisions 24 to 27. A database upgraded by
//! one of those is moved to the separate fork versions, rolling the main schema back to revision 23 so the upstream
//! revisions that took those numbers get applied. If one of those builds opens a database after the split, it applies
//! its fork revisions again on top of the upstream ones, which changes nothing but the main version. That version is
//! put back to what the last build that knew about the split left it at.
FYCORE_EXPORT bool prepareDatabase(const DbConnectionProvider& dbProvider, int mainVersion);
//! Upgrades the fork tables, then records the main schema versions for prepareDatabase().
FYCORE_EXPORT DbSchema::UpgradeResult upgradeDatabase(const DbConnectionProvider& dbProvider,
                                                      int targetVersion = CurrentVersion);
} // namespace ForkSchema
} // namespace Fooyin
