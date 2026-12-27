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

#include "gui/librarybrowser/browserlibrary.h"
#include "gui/librarybrowser/coverindex.h"

#include <core/engine/audioloader.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <set>

using namespace Qt::StringLiterals;
using namespace Fooyin::LibraryBrowser;

namespace Fooyin::Testing {
namespace {
constexpr auto Root = "/music"_L1;

Track makeTrack(const QString& path, const QString& title, const QString& artist, const QString& album,
                const QString& number = {}, int libraryId = 1)
{
    Track track{QString{Root} + u'/' + path};
    track.setLibraryId(libraryId);
    track.setTitle(title);
    if(!artist.isEmpty()) {
        track.setArtists({artist});
    }
    track.setAlbum(album);
    track.setTrackNumber(number);
    track.setDuration(60000);
    return track;
}

LibraryInfoMap libraries()
{
    return {{1, {.name = u"Music"_s, .path = QString{Root}, .id = 1}},
            {2, {.name = u"Games"_s, .path = u"/games"_s, .id = 2}}};
}

QStringList albumTitles(const Library& library, const std::vector<int>& albums)
{
    QStringList titles;
    for(const int index : albums) {
        titles.append(library.albums[static_cast<size_t>(index)].title);
    }
    return titles;
}

QStringList trackTitles(const Library& library, const std::vector<int>& tracks)
{
    QStringList titles;
    for(const int index : tracks) {
        titles.append(library.tracks[static_cast<size_t>(index)].title);
    }
    return titles;
}
} // namespace

TEST(LibraryBrowserTest, AlbumsAreFoldersAndDiscsBelongTogether)
{
    const TrackList tracks{makeTrack(u"Band/First/CD2/01.flac"_s, u"C"_s, u"Band feat. X"_s, u"First"_s, u"1"_s),
                           makeTrack(u"Band/First/CD1/02.flac"_s, u"B"_s, u"Band"_s, u"First"_s, u"2/9"_s),
                           makeTrack(u"Band/First/CD1/01.flac"_s, u"A"_s, u"Band"_s, u"First"_s, u"1"_s)};
    TrackList discs{tracks};
    discs[0].setDiscNumber(u"2"_s);

    const auto library = Library::build(discs, libraries());

    ASSERT_EQ(1, library.albums.size());
    ASSERT_EQ(1, library.artists.size());
    EXPECT_EQ(u"Band"_s, library.artists.front().name);
    EXPECT_EQ(u"Band/First"_s, library.albums.front().folder);
    EXPECT_EQ((QStringList{u"A"_s, u"B"_s, u"C"_s}), trackTitles(library, library.albums.front().tracks));
}

TEST(LibraryBrowserTest, FlatFolderIsSplitByAlbumTag)
{
    const TrackList tracks{
        makeTrack(u"a.mp3"_s, u"A"_s, u"One"_s, u"First"_s), makeTrack(u"b.mp3"_s, u"B"_s, u"Two"_s, u"Second"_s),
        makeTrack(u"c.mp3"_s, u"C"_s, u"Two"_s, u"second"_s), makeTrack(u"d.mp3"_s, u""_s, u""_s, u""_s)};

    const auto library = Library::build(tracks, libraries());

    ASSERT_EQ(3, library.albums.size());
    std::set<QString> names;
    for(const Artist& artist : library.artists) {
        names.insert(artist.name);
    }
    EXPECT_EQ((std::set<QString>{u"One"_s, u"Two"_s, u"Unknown artist"_s}), names);

    // Untagged files show their file name
    const auto untagged = library.filterTracks({.text = {}, .genre = {}, .years = {}, .flag = Flag::NoTitle});
    EXPECT_EQ(QStringList{u"d"_s}, trackTitles(library, untagged));
}

TEST(LibraryBrowserTest, MixedArtistsWithoutAlbumArtistAreVarious)
{
    const TrackList tracks{makeTrack(u"Mix/1.mp3"_s, u"A"_s, u"One"_s, u"Mix"_s, u"1"_s),
                           makeTrack(u"Mix/2.mp3"_s, u"B"_s, u"Two"_s, u"Mix"_s, u"2"_s)};

    const auto library = Library::build(tracks, libraries());

    ASSERT_EQ(1, library.artists.size());
    EXPECT_EQ(u"Various Artists"_s, library.artists.front().name);
}

TEST(LibraryBrowserTest, FiltersCombine)
{
    TrackList tracks{makeTrack(u"A/One/1.mp3"_s, u"Blue Pear"_s, u"Alpha"_s, u"One"_s, u"1"_s),
                     makeTrack(u"A/One/2.mp3"_s, u"Red Pear"_s, u"Alpha"_s, u"One"_s, u"2"_s),
                     makeTrack(u"B/Two/1.mp3"_s, u"ÉTÉ blue"_s, u"Beta"_s, u"Two"_s, u"1"_s)};
    tracks[0].setGenres({u"Rock; Jazz"_s});
    tracks[1].setGenres({u"Rock"_s});
    tracks[2].setGenres({u"Jazz"_s});
    tracks[0].setDate(u"1994-05-01"_s);
    tracks[1].setDate(u"1994"_s);
    tracks[2].setDate(u"2003"_s);

    const auto library = Library::build(tracks, libraries());
    const auto count   = [&library](const Filter& filter) {
        return library.filterTracks(filter).size();
    };

    EXPECT_EQ(3, count({}));
    EXPECT_EQ(2, count({.text = u"  BLUE "_s, .genre = {}, .years = {}, .flag = {}}));
    EXPECT_EQ(1, count({.text = u"blue alpha"_s, .genre = {}, .years = {}, .flag = {}}));
    EXPECT_EQ(1, count({.text = u"été"_s, .genre = {}, .years = {}, .flag = {}}));
    EXPECT_EQ(2, count({.text = {}, .genre = u"Jazz"_s, .years = {}, .flag = {}}));
    EXPECT_EQ(1, count({.text = {}, .genre = u"Jazz"_s, .years = std::pair{1990, 1999}, .flag = {}}));
    EXPECT_EQ(0, count({.text = {}, .genre = u"Folk"_s, .years = {}, .flag = {}}));
}

TEST(LibraryBrowserTest, SortsNaturallyWithBlanksLast)
{
    TrackList tracks{makeTrack(u"A/One/1.mp3"_s, u"Part 10"_s, u"Alpha"_s, u"One"_s, u"1"_s),
                     makeTrack(u"A/One/2.mp3"_s, u"part 2"_s, u"Alpha"_s, u"One"_s, u"2"_s),
                     makeTrack(u"B/Two/1.mp3"_s, u"Other"_s, u"Beta"_s, u"Two"_s)};
    tracks[0].setDate(u"2001"_s);
    tracks[1].setDate(u"1999"_s);

    const auto library = Library::build(tracks, libraries());
    auto rows          = library.filterTracks({});

    library.sortTracks(rows, TrackColumn::Title, true);
    EXPECT_EQ((QStringList{u"Other"_s, u"part 2"_s, u"Part 10"_s}), trackTitles(library, rows));
    library.sortTracks(rows, TrackColumn::Year, true);
    EXPECT_EQ((QStringList{u"part 2"_s, u"Part 10"_s, u"Other"_s}), trackTitles(library, rows));
    library.sortTracks(rows, TrackColumn::Year, false);
    EXPECT_EQ((QStringList{u"Part 10"_s, u"part 2"_s, u"Other"_s}), trackTitles(library, rows));

    EXPECT_EQ((QStringList{u"One"_s, u"Two"_s}), albumTitles(library, library.albumsOf(rows, AlbumSort::Oldest)));
    EXPECT_EQ((QStringList{u"One"_s, u"Two"_s}), albumTitles(library, library.albumsOf(rows, AlbumSort::Newest)));
}

TEST(LibraryBrowserTest, CountsGaps)
{
    TrackList tracks{makeTrack(u"A/One/1.mp3"_s, u"Same"_s, u"Alpha"_s, u"One"_s, u"1"_s),
                     makeTrack(u"A/Two/1.mp3"_s, u"same"_s, u"alpha"_s, u"Two"_s)};
    tracks[0].addExtraTag(u"LYRICS"_s, u"[00:12.00] la la"_s);
    tracks[1].addExtraTag(u"LYRICS"_s, u"la la"_s);
    tracks[0].addExtraTag(u"MUSICBRAINZ_TRACKID"_s, u"x"_s);

    auto library     = Library::build(tracks, libraries());
    const auto count = [&library](Flag flag) {
        return library.flagCounts[static_cast<size_t>(flag)];
    };

    EXPECT_EQ(1, count(Flag::NoTrackNumber));
    EXPECT_EQ(0, count(Flag::NoLyrics));
    EXPECT_EQ(1, count(Flag::UnsyncedLyrics));
    EXPECT_EQ(1, count(Flag::NoMusicBrainz));
    EXPECT_EQ(2, count(Flag::Duplicate));
    // Nothing is known about covers before the files have been read
    EXPECT_EQ(0, count(Flag::NoCover));
    EXPECT_EQ(2, library.unknownFiles);

    library.applyFiles(
        [](const Track& track) {
            FileInfo info;
            info.known = true;
            if(track.album() == "One"_L1) {
                info.hash  = u"abc"_s;
                info.width = info.height = 300;
            }
            return info;
        },
        [](const QString&) { return CoverColour{.colour = Qt::red, .key = 10.0}; });

    EXPECT_EQ(1, count(Flag::NoCover));
    EXPECT_EQ(1, count(Flag::SmallCover));
    EXPECT_EQ(0, library.unknownFiles);
}

TEST(LibraryBrowserTest, DetectsTimestamps)
{
    EXPECT_TRUE(hasTimestamps(u"[00:12.34]Hello"_s));
    EXPECT_TRUE(hasTimestamps(u"title\n  [1:02] Hello"_s));
    EXPECT_FALSE(hasTimestamps(u"[Chorus]\nHello [00:12]"_s));
    EXPECT_FALSE(hasTimestamps({}));
}

TEST(LibraryBrowserTest, DominantColourIgnoresNeutralBackground)
{
    QImage cover{200, 200, QImage::Format_RGB32};
    cover.fill(Qt::white);
    {
        QPainter painter{&cover};
        painter.fillRect(40, 40, 90, 90, QColor{200, 40, 40});
    }
    const auto [colour, key] = CoverIndex::dominantColour(cover);
    EXPECT_GT(colour.red(), 150);
    EXPECT_LT(colour.green(), 90);
    EXPECT_GE(key, 10.0);

    cover.fill(QColor{120, 120, 120});
    EXPECT_LT(CoverIndex::dominantColour(cover).key, 1.0);
}

TEST(LibraryBrowserTest, IndexReadsFolderArtOnceAndNoticesChanges)
{
    // Waiting for signals needs an event loop
    int argc{0};
    const QCoreApplication app{argc, nullptr};

    QTemporaryDir dir;
    const QString album = dir.filePath(u"Band/Album"_s);
    ASSERT_TRUE(QDir{}.mkpath(album + u"/CD1"_s));

    QImage cover{800, 600, QImage::Format_RGB32};
    cover.fill(QColor{30, 120, 200});
    ASSERT_TRUE(cover.save(album + u"/Folder.PNG"_s, "PNG"));
    for(const auto& name : {u"/CD1/1.mp3"_s, u"/CD1/1.lrc"_s}) {
        QFile file{album + name};
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("x");
    }

    Track track{album + u"/CD1/1.mp3"_s};
    track.setModifiedTime(1234);

    const auto loader = std::make_shared<AudioLoader>();
    const auto update = [&](CoverIndex& index) {
        QSignalSpy finished{&index, &CoverIndex::finished};
        index.update({track});
        // Loading the image plugins can take long when the disk is busy
        return !finished.isEmpty() || finished.wait(120000);
    };

    QString hash;
    {
        CoverIndex index{loader, dir.filePath(u"cache"_s)};
        ASSERT_TRUE(update(index));
        const FileInfo info = index.fileInfo(track);
        EXPECT_TRUE(info.known);
        EXPECT_TRUE(info.hasLrc);
        EXPECT_EQ(FileInfo::Source::Folder, info.source);
        EXPECT_EQ(800, info.width);
        EXPECT_EQ(600, info.height);
        hash = info.hash;
        EXPECT_TRUE(QFileInfo::exists(index.thumbnailPath(hash)));
        EXPECT_GT(index.colour(hash).colour.blue(), 150);
    }
    {
        // Known right away the next time
        CoverIndex index{loader, dir.filePath(u"cache"_s)};
        index.load();
        EXPECT_EQ(hash, index.fileInfo(track).hash);
        EXPECT_EQ(800, index.fileInfo(track).width);

        Track retagged{track};
        retagged.setModifiedTime(5678);
        EXPECT_FALSE(index.fileInfo(retagged).known);

        QFile::remove(index.thumbnailPath(hash));
    }
    {
        CoverIndex index{loader, dir.filePath(u"cache"_s)};
        index.load();
        EXPECT_FALSE(index.fileInfo(track).known);
        ASSERT_TRUE(update(index));
        EXPECT_TRUE(QFileInfo::exists(index.thumbnailPath(hash)));
    }
}

TEST(LibraryBrowserTest, HandlesHugeLibraries)
{
    TrackList tracks;
    constexpr int Albums = 10000;
    constexpr int Each   = 10;
    for(int album{0}; album < Albums; ++album) {
        for(int i{0}; i < Each; ++i) {
            auto track = makeTrack(u"Artist %1/Album %2/%3.flac"_s.arg(album / 5).arg(album).arg(i),
                                   u"Song %1 of %2"_s.arg(i).arg(album), u"Artist %1"_s.arg(album / 5),
                                   u"Album %1"_s.arg(album), QString::number(i + 1));
            track.setGenres({u"Genre %1"_s.arg(album % 200)});
            track.setDate(QString::number(1950 + album % 75));
            tracks.push_back(track);
        }
    }

    QElapsedTimer timer;
    timer.start();
    const auto library = Library::build(tracks, libraries());
    const auto built   = timer.restart();

    const auto rows     = library.filterTracks({.text = u"song 99"_s, .genre = {}, .years = {}, .flag = {}});
    const auto filtered = timer.restart();
    auto all            = library.filterTracks({});
    timer.restart();
    const auto albums  = library.albumsOf(all, AlbumSort::Artist);
    const auto grouped = timer.restart();
    library.sortTracks(all, TrackColumn::Title, true);
    const auto sorted = timer.restart();

    printf("100k tracks: build %lld ms, search %lld ms, albums %lld ms, sort %lld ms\n", static_cast<long long>(built),
           static_cast<long long>(filtered), static_cast<long long>(grouped), static_cast<long long>(sorted));

    EXPECT_EQ(Albums, library.albums.size());
    EXPECT_EQ(Albums, albums.size());
    EXPECT_FALSE(rows.empty());
}
} // namespace Fooyin::Testing
