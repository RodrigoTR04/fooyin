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

#include "fygui_export.h"

#include <core/library/libraryinfo.h>
#include <core/track.h>

#include <QByteArray>
#include <QColor>
#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace Fooyin::LibraryBrowser {
//! What is known about the artwork and sidecar files of one audio file.
struct FileInfo
{
    enum class Source : uint8_t
    {
        None = 0,
        Embedded,
        Folder
    };

    //! False until the file has been looked at.
    bool known{false};
    Source source{Source::None};
    //! Has an .lrc file next to it.
    bool hasLrc{false};
    //! SHA-1 of the image, which is also the name of its thumbnail. Empty without artwork.
    QString hash;
    int width{0};
    int height{0};
    qint64 bytes{0};
};

struct CoverColour
{
    QColor colour;
    //! Position along the colour wheel, neutral colours first.
    double key{999.0};
};

enum class Flag : uint8_t
{
    NoTrackNumber = 0,
    NoLyrics,
    UnsyncedLyrics,
    NoMusicBrainz,
    NoBpm,
    NoComposer,
    NoCopyright,
    NoAlbumArtist,
    SmallCover,
    Duplicate,
    NoTitle,
    NoArtist,
    NoAlbum,
    NoGenre,
    NoYear,
    NoCover,
    Count
};
constexpr auto FlagCount = static_cast<size_t>(Flag::Count);

constexpr uint32_t flagBit(Flag flag)
{
    return 1U << static_cast<uint32_t>(flag);
}

struct TrackRow
{
    Track track;
    QString title;
    QString artist;
    QString album;
    QString genre;
    //! Lower-case UTF-8 text searched by the filter.
    QByteArray search;
    //! Indexes into Library::genres.
    std::vector<int> genres;
    int fileIndex{-1};
    int albumIndex{-1};
    int artistIndex{-1};
    int albumPos{0};
    int trackNumber{0};
    int discNumber{0};
    int discTotal{0};
    int year{0};
    int bpm{0};
    int bitrate{0};
    double duration{0.0};
    uint32_t flags{0};
    bool hasLyrics{false};
    bool lyricsSynced{false};
    bool hasMusicBrainz{false};
    //! Positions of the texts in collation order, so sorting never compares strings.
    int titleRank{0};
    int artistRank{0};
    int albumRank{0};
    int genreRank{0};
};

struct Album
{
    int artistIndex{-1};
    int source{0};
    QString folder;
    QString title;
    QString artist;
    int year{0};
    double duration{0.0};
    uint64_t fileSize{0};
    uint64_t modified{0};
    QString copyright;
    QString label;
    QStringList genres;
    //! Indexes into Library::tracks in disc and track order.
    std::vector<int> tracks;
    int titleRank{0};
    int artistRank{0};
    //! False while the artwork of some of its files hasn't been read yet and no cover is known.
    bool coverKnown{false};
    QString cover;
    CoverColour colour;
};

struct Artist
{
    int source{0};
    QString name;
    int trackCount{0};
    double duration{0.0};
    std::vector<int> albums;
    int nameRank{0};
    bool coverKnown{false};
    //! Up to four covers for the mosaic.
    QStringList covers;
};

struct Genre
{
    QString name;
    int trackCount{0};
    int rank{0};
    //! Ordered by cover colour.
    std::vector<int> albums;
};

struct Year
{
    int year{0};
    int trackCount{0};
    //! Ordered by cover colour.
    std::vector<int> albums;
};

struct Source
{
    int libraryId{-1};
    QString label;
    int trackCount{0};
    double duration{0.0};
};

struct File
{
    Track track;
    FileInfo info;
};

struct Filter
{
    QString text;
    //! Genre name; names survive the library being rebuilt, indexes don't.
    QString genre;
    std::optional<std::pair<int, int>> years;
    std::optional<Flag> flag;

    [[nodiscard]] bool isActive() const
    {
        return !text.isEmpty() || !genre.isEmpty() || years || flag;
    }
};

enum class AlbumSort : uint8_t
{
    Artist = 0,
    Title,
    Newest,
    Oldest,
    Tracks,
    Duration,
    Added
};

enum class ArtistSort : uint8_t
{
    Name = 0,
    Albums,
    Tracks,
    Duration
};

enum class TrackColumn : uint8_t
{
    Cover = 0,
    Number,
    Title,
    Artist,
    Album,
    Year,
    Genre,
    Duration,
    Bitrate,
    Bpm,
    Tags,
    Count
};

/*!
 * Everything the library browser shows, grouped and counted once so that views only look things up.
 *
 * An album is a folder; a "CD1" or "Disc 2" subfolder belongs to its parent. When most of a library is laid out as
 * Artist/Album/tracks the artist is the folder's name, otherwise it comes from the tags.
 */
struct Library
{
    using FileLookup   = std::function<FileInfo(const Track& track)>;
    using ColourLookup = std::function<CoverColour(const QString& hash)>;

    std::vector<Source> sources;
    std::vector<TrackRow> tracks;
    std::vector<Album> albums;
    std::vector<Artist> artists;
    std::vector<Genre> genres;
    std::vector<Year> years;
    std::vector<File> files;
    std::array<int, FlagCount> flagCounts{};
    double duration{0.0};
    uint64_t fileSize{0};
    //! Average in kbps.
    double averageBitrate{0.0};
    int unknownFiles{0};

    //! Doesn't touch any files, so it's safe and fast to call from any thread.
    static Library build(const TrackList& tracks, const LibraryInfoMap& libraries);

    //! Fills in everything that depends on artwork and .lrc files.
    void applyFiles(const FileLookup& files, const ColourLookup& colours);

    [[nodiscard]] std::vector<int> filterTracks(const Filter& filter) const;
    [[nodiscard]] std::vector<int> albumsOf(const std::vector<int>& trackIndexes, AlbumSort sort) const;
    [[nodiscard]] std::vector<int> artistsOf(const std::vector<int>& trackIndexes, ArtistSort sort) const;
    void sortTracks(std::vector<int>& trackIndexes, TrackColumn column, bool ascending) const;
    //! Albums of an artist, oldest first.
    [[nodiscard]] std::vector<int> artistAlbums(int artistIndex) const;

    [[nodiscard]] TrackList tracksOfAlbum(int albumIndex) const;
    [[nodiscard]] TrackList tracksOfArtist(int artistIndex) const;
    [[nodiscard]] const FileInfo& fileInfo(const TrackRow& row) const;
};

struct Lyrics
{
    QString text;
    bool synced{false};
};
Lyrics lyricsFromTags(const Track& track);
//! Returns true if @p text has a line that starts with an [mm:ss] timestamp.
bool hasTimestamps(const QString& text);
//! First of the extra tags @p names that has a value, with multiple values joined by "; ".
QString firstExtraTag(const Track& track, const QStringList& names);
} // namespace Fooyin::LibraryBrowser
