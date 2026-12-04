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

//! Older builds of the fork kept its revisions in dbschema.xml as revisions 24 to 27. Moves a database upgraded by
//! one of those to the separate fork versions, rolling the main schema back to revision 23 so the upstream revisions
//! that took those numbers get applied. Does nothing for any other database. Must run before the main upgrade.
FYCORE_EXPORT bool splitLegacyRevisions(const DbConnectionProvider& dbProvider);
FYCORE_EXPORT DbSchema::UpgradeResult upgradeDatabase(const DbConnectionProvider& dbProvider,
                                                      int targetVersion = CurrentVersion);
} // namespace ForkSchema
} // namespace Fooyin
