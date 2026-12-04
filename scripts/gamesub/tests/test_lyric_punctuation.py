"""Sentence-final periods are a lyric presentation rule, not a database edit."""
import unittest
from gamesub.music import lyric_text, song_snapshot
from gamesub.live import Display
from gamesub.tracker import Timeline
from gamesub.fingerprint import Match

class LyricPunctuationTests(unittest.TestCase):
    def test_removes_chinese_english_and_fullwidth_periods(self):
        for src,expected in [('回家。','回家'),('Go home.','Go home'),('句末．','句末'),('Go...','Go'),('结束。。','结束')]:
            with self.subTest(text=src):self.assertEqual(lyric_text(src),expected)
    def test_cleans_each_line_and_period_before_closing_quotes(self):
        self.assertEqual(lyric_text('第一行。\r\nSecond line.  '),'第一行\nSecond line')
        self.assertEqual(lyric_text('他说“回家。”'),'他说“回家”')
        self.assertEqual(lyric_text('She said "go home."'),'She said "go home"')
        self.assertEqual(lyric_text('(Go home.)'),'(Go home)')
    def test_keeps_internal_punctuation_and_other_end_marks(self):
        for text in ('Why?','别走！','Wait…','Mr. Jones','1.50','他说：走吧，朋友','It\'s fine'):
            self.assertEqual(lyric_text(text),text)
    def test_only_period_text_becomes_empty(self):
        self.assertEqual(lyric_text('。 . '),'')
        self.assertEqual(lyric_text(None),'')
    def test_song_window_is_formatted_without_mutating_cues_or_metadata(self):
        cues=[(0,3,'Past.','过去。',''),(3,6,'Now.','现在。',''),(6,9,'Next.','接着。','')]
        line=Timeline('LOCKED','song',3.1,100,110,Match('song',3.1,100,.9,20,0,.1))
        metadata=dict(title='A Title.',artist='Artist.',instrumental=False)
        result=song_snapshot(metadata,cues,line,20,0,100)
        self.assertEqual([r['original'] for r in result['cues']],['Past','Now','Next'])
        self.assertEqual([r['translation'] for r in result['cues']],['过去','现在','接着'])
        self.assertEqual(result['title'],'A Title.')
        self.assertEqual(result['current_index'],1)
        self.assertEqual(result['position_seconds'],3.1)
        self.assertEqual(cues[1][2:4],('Now.','现在。'))
    def test_normal_caption_fallback_formats_music_only(self):
        d=Display();d.duration=20;d.cues=[(0,9,'Lyric.','歌词。','')]
        d.line=Timeline('LOCKED','song',3.1,100,110,Match('song',3.1,100,.9,20,0,.1))
        d.source_kind='music'
        self.assertEqual((d.snapshot(100)['source_text'],d.snapshot(100)['translated_text']),('Lyric','歌词'))
        d.source_kind='radio'
        self.assertEqual((d.snapshot(100)['source_text'],d.snapshot(100)['translated_text']),('Lyric.','歌词。'))

if __name__=='__main__':unittest.main()
