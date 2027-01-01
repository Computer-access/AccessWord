// Sound for the narration of a presentation: the microphone, listening again, and the computer voices of Windows.
// Everything that waits for a device is on a thread of its own, so a microphone or voice that does not answer never
// stops the window. Sound is always one channel of 16 bits, 48000 times a second.
#pragma once
#include <windows.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace snd {

const int kRate = 48000;
typedef std::vector<short> Pcm;
inline int Ms(size_t samples) { return (int)(samples * 1000 / kRate); }
inline size_t Samples(int ms) { return (size_t)ms * kRate / 1000; }

// WAV files. A file that was cut off (the program ended while recording) is read as far as it goes.
bool ReadWav(const std::wstring& path, Pcm& out);
bool WriteWav(const std::wstring& path, const Pcm& p);
int WavMs(const std::wstring& path);                  // its length, -1: it is not there or no sound
Pcm Resample(const Pcm& p, int from, int to);

enum Heard { HEARD_WELL, HEARD_NOTHING, HEARD_QUIET, HEARD_LOUD };
Heard Judge(int peak, long long clipped, long long samples);
// As it goes into the video: without the silence and the clicks of the keys before and after the words, evenly loud, and
// with shorter pauses where somebody looked for the next line.
struct Gone { size_t from, to; };                     // what was taken out, in samples of the recording
Pcm Cleaned(const Pcm& p, std::vector<Gone>* gone = nullptr);
size_t InCleaned(size_t at, const std::vector<Gone>& gone);
size_t InRecording(size_t at, const std::vector<Gone>& gone);
// Where the last words before this moment begin, just after the pause before them; 0: at the very beginning
size_t LastWords(const Pcm& p, size_t at);

std::vector<std::wstring> Microphones();              // as Windows names them
extern std::wstring g_testMicrophone;                 // --test-microphone: a .wav file in place of the microphone

class Recorder {
public:
    enum State { OFF, OPENING, RECORDING, PAUSED, BACK, DONE, FAILED };   // BACK: the sound before the mistake is played
    ~Recorder() { Drop(); }
    // hush: called on the other thread just before the sign that recording begins (it stops the screen reader)
    // before: the recording begins with this, and goes on from there; its last seconds are played first. marks: the ones in it
    void Start(const std::wstring& path, const std::wstring& microphone, bool sign, void (*hush)(), Pcm before = Pcm(), std::vector<int> marks = {});
    void Finish();                                    // the state becomes DONE a moment later
    void Drop();                                      // the file is deleted
    void Keep();                                      // after DONE: the file belongs to somebody else now
    void Pause(bool on);
    void Back();                                      // takes back the last words, plays what is before them, and goes on after a tone
    int Backs() const;                                // how many times it went back
    int BackFrom() const;                             // ms: where the words began that were taken back last
    void Mark();                                      // this moment, for a point that appears
    State Now() const;
    int Length() const;                               // ms
    int Loudness() const;                             // 0 to 100, of the last moment
    std::wstring Why() const;                         // FAILED: the reason
    std::vector<int> Marks() const;
    Heard Result() const;
    struct Shared;
private:
    std::shared_ptr<Shared> s_;
};

class Player {
public:
    ~Player() { Stop(); }
    void Play(Pcm p);
    void Stop();
    bool Playing() const;
    int At() const;                                   // ms since it began
    bool Failed() const;                              // no loudspeaker or headphones
    struct Shared;
private:
    std::shared_ptr<Shared> s_;
};
void Sign(bool begin);                                // a short tone; comes back when it is over

struct Voice {
    std::wstring id, name;
    std::vector<int> langs;                           // LANGID
    bool Speaks(int lang) const { for (int l : langs) if ((l & 0x3FF) == (lang & 0x3FF)) return true; return false; }
};
// These two can take long. They belong on another thread (Work in narrui.cpp).
std::vector<Voice> Voices();
bool SpeakTo(const std::wstring& voiceId, int rate, const std::wstring& text, Pcm& out, const std::atomic<bool>& stop, std::wstring& err);
int LangOf(const std::wstring& text);                 // LANGID by the letters: 0x44B Kannada, 0x439 for Hindi and Sanskrit, 0x409 for Latin letters, 0: no letters
std::wstring LangName(int lang);                      // "Kannada"
int VoiceFor(const std::vector<Voice>& v, int lang, const std::wstring& wanted);   // the wanted one when it speaks this language, -1: none

}  // namespace snd
