#include "global.h"
#include "SlapVisualInterfaces.h"

#include "RageDisplay.h"
#include "RageLog.h"
#include "RageSurfaceUtils.h"
#include "RageTextureManager.h"

#include "Slap.h"

namespace Slap {
    void BlitSlot(RageSurface* src, RageSurface* dst, int dstX, int dstY) {
        if (src == nullptr || dst == nullptr) {
            LOG->Warn("Source or destination surface is null");
            return;
        }
        if (!src->fmt.Equivalent(dst->fmt)) {
            LOG->Warn("Source and destination formats are not equivalent");
            return;
        }

        // No scaling, just translation.
        LOG->Info("Blit request for %i x %i from %i, %i to %i, %i", src->w, src->h, 0, 0, dstX, dstY);
        LOG->Info("Source: %i x %i, Destination: %i x %i", src->w, src->h, dst->w, dst->h);
        int dstXValid = std::clamp(dstX, 0, dst->w);
        int dstYValid = std::clamp(dstY, 0, dst->h);
        int srcXValid = std::clamp(dstX - dstXValid, 0, src->w);
        int srcYValid = std::clamp(dstY - dstYValid, 0, src->h);
        int copyWidth = std::min(dst->w - dstXValid, src->w - srcXValid);
        int copyHeight = std::min(dst->h - dstYValid, src->h - srcYValid);
        LOG->Info("Blitting %i x %i from %i, %i to %i, %i", copyWidth, copyHeight, srcXValid, srcYValid, dstXValid, dstYValid);

        int bpp = src->format->BytesPerPixel;
        for (int y = 0; y < copyHeight; ++y) {
            memcpy(
                dst->pixels + (dstYValid + y) * dst->pitch + dstXValid * bpp,
                src->pixels + (srcYValid + y) * src->pitch + srcXValid * bpp,
                copyWidth * bpp
            );
        }
    }

    SlapSpectrogramTexture::SlapSpectrogramTexture(RageTextureID textureID, RageSurface *spectrogram, int numSlotsW = 1, int numSlotsH = 1) : 
        RageTexture(textureID), 
        m_spectrogram(spectrogram),
        m_uTexHandle(0),
        m_numSlotsW(numSlotsW),
        m_numSlotsH(numSlotsH)
    {
        Create();
    }

    SlapSpectrogramTexture::~SlapSpectrogramTexture() {
        Destroy();
    }

    void SlapSpectrogramTexture::Destroy() {
        DISPLAY->DeleteTexture(m_uTexHandle);
        m_uTexHandle = 0;
        if (m_spectrogram != nullptr) {
            delete m_spectrogram;
            m_spectrogram = nullptr;
        }
    }

    void SlapSpectrogramTexture::Create() {
        RageTextureID actualID = GetID();
        // actualID.Policy = RageTextureID::TEX_VOLATILE;

        // Tolerate empty spectrogram.
        if (m_spectrogram == nullptr) {
            m_spectrogram = RageSurfaceUtils::MakeDummySurface(64, 64);
            ASSERT(m_spectrogram != nullptr);
        }
        
        // Number of slots must be at least 1.
        if (m_numSlotsW < 1 || m_numSlotsH < 1) {
            LOG->Warn("Number of spectrogram slots must be at least 1");
            m_numSlotsW = 1;
            m_numSlotsH = 1;
        }

        // Spectrogram defines source dimensions.
        m_iSourceWidth = m_spectrogram->w * m_numSlotsW;
        m_iSourceHeight = m_spectrogram->h * m_numSlotsH;

        // Texture dimensions should be powers of two.
        m_iTextureWidth = power_of_two(m_iSourceWidth);
        m_iTextureHeight = power_of_two(m_iSourceHeight);

        // Image dimensions are the same as the source.
        m_iImageWidth = m_iSourceWidth;
        m_iImageHeight = m_iSourceHeight;

        // Only one frame (we'll use texcoords to select specific slots).
        m_iFramesWide = 1;
        m_iFramesHigh = 1;
    
        // Make sure texture dimensions aren't over max.
        static const int iMaxTextureSize = DISPLAY->GetMaxTextureSize();
        ASSERT_M( m_iTextureWidth <= iMaxTextureSize, ssprintf("w %i, %i", m_iTextureWidth, iMaxTextureSize) );
        ASSERT_M( m_iTextureHeight <= iMaxTextureSize, ssprintf("h %i, %i", m_iTextureHeight, iMaxTextureSize) );

        // Create texture from spectrogram surface data.
        RageSurfaceUtils::ConvertSurface(
            m_spectrogram,
            m_iTextureWidth,
            m_iTextureHeight,
            m_spectrogram->fmt.BitsPerPixel,
            m_spectrogram->fmt.Mask[0],
            m_spectrogram->fmt.Mask[1],
            m_spectrogram->fmt.Mask[2],
            m_spectrogram->fmt.Mask[3]
        );
        m_uTexHandle = DISPLAY->CreateTexture(RagePixelFormat_RGBA8, m_spectrogram, false);
        CreateFrameRects();
        
        if (TEXTUREMAN->IsTextureRegistered(actualID)) {
            LOG->Warn("Spectrogram texture for %s already registered", GetID().filename.c_str());
        }
        else {
            TEXTUREMAN->RegisterTexture(actualID, this);
            // TEXTUREMAN->UnloadTexture(this);
        }
    }

    void SlapSpectrogramTexture::SetSpectrogram(RageSurface* spectrogram, int slot) {
        if (slot >= m_numSlotsW * m_numSlotsH) {
            LOG->Warn("Index %i is out of bounds for %i x %i slots", slot, m_numSlotsW, m_numSlotsH);
            return;
        }
        if (slot < 0) {
            // Replace the whole texture.
            Destroy();
            m_spectrogram = spectrogram;
            Create();
            return;
        }

        // Update the texture by blitting the contents of the new spectrogram into the appropriate slot.
        // Note that this doesn't support updates to spectrograms that change the size.
        auto slotX = (slot % m_numSlotsW) * spectrogram->w;
        auto slotY = (slot / m_numSlotsW) * spectrogram->h;
        BlitSlot(spectrogram, m_spectrogram, slotX, slotY);
        // DISPLAY->UpdateTexture(m_uTexHandle, m_spectrogram, slotX, slotY, spectrogram->w, spectrogram->h);
        DISPLAY->UpdateTexture(m_uTexHandle, m_spectrogram, 0, 0, m_iTextureWidth, m_iTextureHeight);
    }

    SlapSpectrogramCache::SlapSpectrogramCache(int numSlotsW, int numSlotsH) :
        m_filename(""),
        m_signal(),
        m_config(44100, 1.0f),
        m_fft(m_signal, m_config),
        m_texture(nullptr),
        m_numSlotsW(numSlotsW),
        m_numSlotsH(numSlotsH),
        m_newMusicLoaded(false)
    {
    }

    SlapSpectrogramCache::SlapSpectrogramCache() : SlapSpectrogramCache(1, 1) {
    }

    bool SlapSpectrogramCache::LoadMusic(RString filename) {
        this->m_filename = filename;

        AudioResult result;
        RString error;
        preload_for_fft(result, filename, error);

        if (!error.empty() || result.signal.empty()) {
            LOG->Warn("Failed to preload music file %s: %s", filename.c_str(), error.c_str());
            return false;
        }

        m_filename = filename;
        m_signal = result.signal;
        m_config = FFTConfiguration(result.sampleRate, 1.0f, m_config.size_p2(), m_config.rate_reduction()); // TODO: how do we get max_src_signal?
        m_fft = FFT(m_signal, m_config);
        LOG->Info("Loaded music file %s with sample rate %i and %zu samples", filename.c_str(), result.sampleRate, result.signal.size());
        
        // Create the texture.
        m_texture = new SlapSpectrogramTexture(RageTextureID("spectrogram_" + m_filename), nullptr, m_numSlotsW, m_numSlotsH);
        if (m_texture == nullptr) {
            LOG->Warn("Failed to create spectrogram texture for %s", filename.c_str());
            return false;
        }
        LOG->Info("Constructed and registered spectrogram texture for %s", filename.c_str());

        m_newMusicLoaded = true;

        return true;
    }

    RageTexture* SlapSpectrogramCache::GetTexture() const {
        return m_texture;
    }

    RString SlapSpectrogramCache::GetFilename() const {
        return m_filename;
    }

    void SlapSpectrogramCache::Refresh() {
        if (m_texture == nullptr) {
            LOG->Warn("Spectrogram texture is not initialized");
            return;
        }
        LOG->Info("Refreshing spectrogram cache");
        m_texture->Destroy();
        m_texture->Create();
    }
    
    SlapSpectrogramFull::SlapSpectrogramFull() : SlapSpectrogramCache(1, 1) {
    }

    void SlapSpectrogramFull::Update(double start, double end, double step) {
        if (m_texture == nullptr) {
            LOG->Warn("Spectrogram texture is not initialized");
            return;
        }
        auto spectrogram_data = spectrogram(m_fft, start, end, step, heatmap, false, true);
        if (spectrogram_data == nullptr) {
            LOG->Warn("Failed to generate spectrogram for range %f-%f with step %f", start, end, step);
            return;
        }
        LOG->Info("Updated spectrogram range %f-%f with step %f", start, end, step);
        LOG->Info("Spectrogram info: w=%i, h=%i, bpp=%i", spectrogram_data->w, spectrogram_data->h, spectrogram_data->fmt.BitsPerPixel);

        // Force a texture replacement with a slot index of -1.
        m_texture->SetSpectrogram(spectrogram_data, -1);
    }

    SlotCache::SlotCache(size_t max_cache_size) : max_cache_size_(max_cache_size) {
        clear();
    }

    size_t SlotCache::size() const {
        return slots_used_.size();
    }

    size_t SlotCache::max_size() const {
        return max_cache_size_;
    }

    void SlotCache::unset(NoteRow note_row) {
        auto search = slots_lookup_.find(note_row);
        if (search == slots_lookup_.end()) {
            return;
        }
        slots_free_.push_back(search->second->second);
        slots_used_.erase(search->second);
        slots_lookup_.erase(note_row);
    }

    SlotIndex SlotCache::set(NoteRow note_row) {
        // If the slot is in the cache, reuse it.
        // (We still have to pop it back to the front...)
        auto search = slots_lookup_.find(note_row);
        if (search != slots_lookup_.end()) {
            auto slot_index = search->second->second;
            slots_used_.erase(search->second);
            slots_used_.emplace_front(note_row, slot_index);
            slots_lookup_[note_row] = slots_used_.cbegin();
            LOG->Info("Reused slot %i for note row %i", slot_index, note_row);
            return slot_index;
        }

        if (slots_used_.size() >= max_cache_size_) {
            unset(slots_used_.back().first);
            LOG->Info("Unset slot %i for note row %i", slots_used_.back().second, slots_used_.back().first);
        }
        
        if (slots_free_.empty()) {
            LOG->Warn("No free slots available");
            return -1;
        }
        auto slot_index = slots_free_.back();
        slots_free_.pop_back();
        slots_used_.emplace_front(note_row, slot_index);
        slots_lookup_[note_row] = slots_used_.cbegin();
        LOG->Info("Set slot %i for note row %i", slot_index, note_row);
        return slot_index;
    }

    bool SlotCache::has(NoteRow note_row) const {
        return slots_lookup_.find(note_row) != slots_lookup_.end();
    }

    SlotIndex SlotCache::get(NoteRow note_row) const {
        auto search = slots_lookup_.find(note_row);
        if (search == slots_lookup_.end()) {
            LOG->Warn("Note row %i is not in the cache", note_row);
            return -1;
        }
        return search->second->second;
    }

    void SlotCache::clear() {
        slots_used_.clear();
        slots_lookup_.clear();

        slots_free_.clear();
        for (size_t i = 0; i < max_cache_size_; ++i) {
            slots_free_.push_back(max_cache_size_-i-1);
        }
    }

    SlapSpectrogramAtlas::SlapSpectrogramAtlas() :
        SlapSpectrogramCache(8, 8),
        SlotCache(8 * 8),
        m_windowSeconds(0.020),
        m_stepSeconds(0.0005) {
            m_config = FFTConfiguration(
                m_config.sample_rate(),
                m_config.max_src_signal(),
                m_config.size_p2(),
                3,
                m_config.invert()
            );
            m_fft = FFT(m_signal, m_config);
    }

    SlapSpectrogramAtlas::SlapSpectrogramAtlas(int numSlotsW, int numSlotsH, float windowSeconds, float stepSeconds, int rateReduction) :
        SlapSpectrogramCache(numSlotsW, numSlotsH),
        SlotCache(numSlotsW * numSlotsH),
        m_windowSeconds(windowSeconds),
        m_stepSeconds(stepSeconds) {
        m_config = FFTConfiguration(
            m_config.sample_rate(),
            m_config.max_src_signal(),
            m_config.size_p2(),
            rateReduction,
            m_config.invert()
        );
        m_fft = FFT(m_signal, m_config);
    }

    SlotIndex SlapSpectrogramAtlas::Update(NoteRow note_row, double center) {
        if (m_texture == nullptr) {
            LOG->Warn("Spectrogram texture is not initialized");
            return -1;
        }

        // TODO: invalidated by timing/sync changes
        float start = center - m_windowSeconds / 2;
        float end = center + m_windowSeconds / 2;
        SlotIndex slot_index = -1;

        if (has(note_row)) {
            slot_index = get(note_row);
            LOG->Info("Reusing slot %i for note row %i", slot_index, note_row);
        }
        else {
            auto spectrogram_data = spectrogram(m_fft, start, end, m_stepSeconds, heatmap, false, true);
            if (spectrogram_data == nullptr) {
                LOG->Warn("Failed to generate spectrogram for range %f-%f with step %f", start, end, m_stepSeconds);
                return -1;
            }
            LOG->Info("Updated spectrogram range %f-%f with step %f", start, end, m_stepSeconds);
            LOG->Info("Spectrogram info: w=%i, h=%i, bpp=%i", spectrogram_data->w, spectrogram_data->h, spectrogram_data->fmt.BitsPerPixel);
            slot_index = set(note_row);

            if (m_newMusicLoaded) {
                m_texture->SetSpectrogram(spectrogram_data, -1);
                m_newMusicLoaded = false;
            }
            else {
                m_texture->SetSpectrogram(spectrogram_data, slot_index);
            }
        }
        return slot_index;
    }

    void SlapSpectrogramAtlas::Invalidate(NoteRow note_row) {
        unset(note_row);
    }

    void SlapSpectrogramAtlas::InvalidateAll() {
        clear();
    }

    RectF SlapSpectrogramAtlas::GetUVRect(NoteRow note_row) const {
        SlotIndex slot_index = get(note_row);
        if (slot_index == -1) {
            LOG->Warn("Note row %i is not in the cache", note_row);
            return RectF(0, 0, 0, 0);
        }
        int slotX = slot_index % m_numSlotsW;
        int slotY = slot_index / m_numSlotsW;
        return RectF(slotX / float(m_numSlotsW), slotY / float(m_numSlotsH), (slotX + 1) / float(m_numSlotsW), (slotY + 1) / float(m_numSlotsH));
    }

    void SlapSpectrogramAtlas::Refresh() {
        LOG->Info("Refreshing spectrogram atlas");
        SlapSpectrogramCache::Refresh();
        clear();
    }
}