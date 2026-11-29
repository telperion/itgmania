#pragma once

#include <list>
#include <utility>
#include <unordered_map>

#include "RageTexture.h"
#include "RageSurface.h"

#include "SlapFFT.h"

namespace Slap {
    class SlapSpectrogramTexture: public RageTexture {
        public:
            SlapSpectrogramTexture(RageTextureID textureID, RageSurface* spectrogram, int numSlotsW, int numSlotsH);
            ~SlapSpectrogramTexture();
            void Create();
            void Destroy();
            void SetSpectrogram(RageSurface* spectrogram, int slot = 0);
            uintptr_t GetTexHandle() const { return m_uTexHandle; };
        protected:
            RageSurface* m_spectrogram;
            uintptr_t m_uTexHandle;
            int m_numSlotsW;
            int m_numSlotsH;
    };

    class SlapSpectrogramCache {
        public:
            SlapSpectrogramCache();
            SlapSpectrogramCache(int numSlotsW, int numSlotsH);
            bool LoadMusic(RString filename);
            RageTexture* GetTexture() const;
            RString GetFilename() const;
            void Refresh();

        protected:
            RString m_filename;
            Signal m_signal;
            FFTConfiguration m_config;
            FFT m_fft;
            SlapSpectrogramTexture* m_texture;
            int m_numSlotsW;
            int m_numSlotsH;
            bool m_newMusicLoaded;
    };

    class SlapSpectrogramFull : public SlapSpectrogramCache {
        public:
            SlapSpectrogramFull();
            void Update(double start, double end, double step);
    };

    using NoteRow = int;
    using SlotIndex = int;
    using SlotList = std::list<std::pair<NoteRow, SlotIndex>>;
    using SlotListLookup = std::unordered_map<NoteRow, SlotList::const_iterator>;

    class SlotCache {
        public:
            SlotCache(size_t max_cache_size);
            size_t size() const;
            size_t max_size() const;
            void unset(NoteRow note_row);
            bool has(NoteRow note_row) const;
            SlotIndex get(NoteRow note_row) const;
            SlotIndex set(NoteRow note_row);
            void clear();
        protected:
            size_t max_cache_size_;
            std::vector<SlotIndex> slots_free_;
            SlotList slots_used_;
            SlotListLookup slots_lookup_;
    };

    class SlapSpectrogramAtlas : public SlapSpectrogramCache, protected SlotCache {
        public:
            SlapSpectrogramAtlas();
            SlapSpectrogramAtlas(int numSlotsW, int numSlotsH, float windowSeconds, float stepSeconds, int rateReduction);
            SlotIndex Update(NoteRow note_row, double center);
            void Invalidate(NoteRow note_row);
            void InvalidateAll();
            RectF GetUVRect(NoteRow note_row) const;
            int GetNumSlots() const {return m_numSlotsW * m_numSlotsH;}
            void Refresh();
        protected:
            double m_windowSeconds;
            double m_stepSeconds;
    };
}
