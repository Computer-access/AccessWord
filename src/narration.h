// The narration of a presentation: what is to be said on each slide, and the recordings of it. They lie in a folder beside
// the presentation, "Talk - narration", each part in a file of its own, so that nothing is lost when the program ends and
// only what was changed has to be said again. narration.txt in the folder says which file belongs to which words.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "sound.h"

namespace nar {

enum Mode { BY_SENTENCE, BY_PARAGRAPH, WHOLE_SLIDE };        // how much is said in one go
enum Kind { OWN_VOICE, COMPUTER_VOICE, LEFT_OUT };           // LEFT_OUT: this part is not said, and that is meant so

struct Take {
    std::wstring file, text;
    int kind = OWN_VOICE, ms = 0;
    bool going = false;                                      // recording had begun when this was written down
    std::vector<int> marks;                                  // when points appear
};
struct SlideTakes { int mode = -1; std::vector<Take> takes; };
struct Part { std::wstring text; bool title = false; int rest = 0; int take = -1; };  // rest: silence after it, ms

// What is said on a slide: the title, then the notes; without notes the texts of the slide.
struct Script { std::wstring title, notes; std::vector<std::wstring> lines; };
std::vector<Part> PartsOf(const Script& s, int mode);
std::vector<std::wstring> Sentences(const std::wstring& t);

class Store {
public:
    bool Open(const std::wstring& deck);                     // reads what is there; never makes anything. false: it is there but cannot be read
    bool Save(std::wstring& err);                            // makes the folder when it is needed
    static std::wstring FolderOf(const std::wstring& deck);
    static bool Any(const std::wstring& deck);
    static long TopSlide(const std::wstring& deck);          // the highest slide number that has recordings here, 0: none
    static bool CopyAll(const std::wstring& from, const std::wstring& to);  // for Save As; takes time
    std::wstring folder;
    std::map<long, SlideTakes> slides;                       // by the number a slide has in the file, which stays when it is moved
    int saved = 0;                                           // recordings that were going on when the program ended, and are kept
    std::wstring NewFile(long slide);                        // a free name (without the folder)
    std::wstring Path(const Take& t) const { return folder + L"\\" + t.file; }
    // Finds the recording of each part: the words must be the same.
    void Match(long slide, std::vector<Part>& parts) const;
    void Put(long slide, const Take& t);                     // in place of the one with the same words, whose file is deleted
    void Remove(long slide, const std::wstring& text);
    void RemoveSlide(long slide);
};

// The sound of a slide, and when its points appear (ms).
struct Sound { snd::Pcm pcm; std::vector<int> points; bool ok = true; std::vector<std::pair<int, int>> parts; };  // parts: which begins when
Sound SoundOf(const Store& st, long slide, const std::vector<Part>& parts, int points);
int LengthOf(const Store& st, long slide, const std::vector<Part>& parts);   // about, without reading the sound

}  // namespace nar
