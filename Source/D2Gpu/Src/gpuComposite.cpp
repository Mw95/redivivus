// D2Gpu's compositor (gpuComposite.h): D2's draws, recorded by D2Uni, run in palette indices by
// composite.comp over a frame kept on the GPU.
//
// Win32Posix build only.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include "Source/D2Gpu/Src/gpuComposite.h"

#include <string.h>

#include <initializer_list>
#include <unordered_map>
#include <vector>

#include "Source/D2Gpu/Src/gpuShaders.h"
#include "Source/D2Uni/Src/uniInternal.h"

namespace {

constexpr int kTile = 8;  // composite.comp's local size

struct Buffer {
    SDL_GPUBuffer * pBuffer = nullptr;
    Uint32 nSize = 0;
};

struct State {
    SDL_GPUDevice * pDevice = nullptr;
    SDL_GPUComputePipeline * pPipeline = nullptr;
    Buffer tCommands, tBins, tPixels, tTables, tFrame;
    Buffer tWriter;  // per pixel, the last command that changed it, + 1 (composite.comp)
    SDL_GPUTransferBuffer * pUpload = nullptr;
    Uint32 nUploadSize = 0;
    int nWidth = 0, nHeight = 0;
    bool bFrameNew = false;  // made again: black before anything runs

    // The sources, mirrored here so a larger GPU buffer can be filled again.
    std::vector<uint16_t> aSource;
    std::unordered_map<uint64_t, uint32_t> tSourceIndex;
    Uint32 nSourceUploaded = 0;  // pixels of aSource already on the GPU

    std::vector<uint8_t> aTables;  // the set D2 gave, padded to whole words
    std::vector<uint8_t> aInline;  // this frame's, after them
    bool bTablesDirty = false;

    std::vector<Uint32> aBins;  // per tile: first, count; then the lists
    bool bLoggedFailure = false;
};

State g;

void Fail(const char * szWhat) {
    if (!g.bLoggedFailure) {
        LogPrintf("D2Gpu composite: %s: %s", szWhat, SDL_GetError());
        g.bLoggedFailure = true;
    }
}

void DropBuffer(Buffer & b) {
    if (b.pBuffer) {
        SDL_ReleaseGPUBuffer(g.pDevice, b.pBuffer);
    }
    b = Buffer();
}

// The buffer at least nSize bytes (made again, its contents lost, when it must grow).
bool EnsureBuffer(Buffer & b, Uint32 nSize, SDL_GPUBufferUsageFlags nUsage, bool * pbRemade = nullptr) {
    nSize = nSize < 16 ? 16 : (nSize + 15) & ~15u;
    if (b.pBuffer && b.nSize >= nSize) {
        return true;
    }
    Uint32 nNew = b.nSize ? b.nSize : nSize;
    while (nNew < nSize) {
        nNew *= 2;
    }
    DropBuffer(b);
    SDL_GPUBufferCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.usage = nUsage;
    tInfo.size = nNew;
    b.pBuffer = SDL_CreateGPUBuffer(g.pDevice, &tInfo);
    if (!b.pBuffer) {
        return false;
    }
    b.nSize = nNew;
    if (pbRemade) {
        *pbRemade = true;
    }
    return true;
}

bool EnsureUpload(Uint32 nSize) {
    if (g.pUpload && g.nUploadSize >= nSize) {
        return true;
    }
    if (g.pUpload) {
        SDL_ReleaseGPUTransferBuffer(g.pDevice, g.pUpload);
    }
    Uint32 nNew = g.nUploadSize ? g.nUploadSize : 1u << 20;
    while (nNew < nSize) {
        nNew *= 2;
    }
    SDL_GPUTransferBufferCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tInfo.size = nNew;
    g.pUpload = SDL_CreateGPUTransferBuffer(g.pDevice, &tInfo);
    g.nUploadSize = g.pUpload ? nNew : 0;
    return g.pUpload != nullptr;
}

void UploadRange(SDL_GPUCopyPass * pCopy, Uint32 nFrom, const Buffer & b, Uint32 nTo, Uint32 nSize) {
    if (!nSize) {
        return;
    }
    SDL_GPUTransferBufferLocation tSource = {g.pUpload, nFrom};
    SDL_GPUBufferRegion tDest = {b.pBuffer, nTo, nSize};
    SDL_UploadToGPUBuffer(pCopy, &tSource, &tDest, false);
}

// The commands sorted into the tiles each may touch, keeping their order (a counting sort).
void Bin(int nWidth, int nHeight, const GpuCommand * pCommands, int nCommands) {
    const int nTilesX = (nWidth + kTile - 1) / kTile, nTilesY = (nHeight + kTile - 1) / kTile;
    const size_t nTiles = (size_t)nTilesX * (size_t)nTilesY;
    std::vector<Uint32> aCount(nTiles, 0);
    for (int i = 0; i < nCommands; i++) {
        const GpuCommand & c = pCommands[i];
        if (c.nX0 >= c.nX1 || c.nY0 >= c.nY1) {
            continue;
        }
        for (int ty = c.nY0 / kTile; ty <= (c.nY1 - 1) / kTile; ty++) {
            for (int tx = c.nX0 / kTile; tx <= (c.nX1 - 1) / kTile; tx++) {
                aCount[(size_t)ty * nTilesX + tx]++;
            }
        }
    }
    g.aBins.assign(nTiles * 2, 0);
    Uint32 nNext = (Uint32)(nTiles * 2);
    for (size_t t = 0; t < nTiles; t++) {
        g.aBins[t * 2] = nNext;
        nNext += aCount[t];
    }
    g.aBins.resize(nNext);
    for (int i = 0; i < nCommands; i++) {
        const GpuCommand & c = pCommands[i];
        if (c.nX0 >= c.nX1 || c.nY0 >= c.nY1) {
            continue;
        }
        for (int ty = c.nY0 / kTile; ty <= (c.nY1 - 1) / kTile; ty++) {
            for (int tx = c.nX0 / kTile; tx <= (c.nX1 - 1) / kTile; tx++) {
                size_t t = (size_t)ty * nTilesX + tx;
                g.aBins[g.aBins[t * 2] + g.aBins[t * 2 + 1]++] = (Uint32)i;
            }
        }
    }
}

}  // namespace

bool GpuCompositeCreate(SDL_GPUDevice * pDevice) {
    GpuCompositeDestroy();
    g.pDevice = pDevice;
    SDL_GPUComputePipelineCreateInfo tInfo;
    SDL_zero(tInfo);
    SDL_GPUShaderFormat nFormats = SDL_GetGPUShaderFormats(pDevice);
    if (nFormats & SDL_GPU_SHADERFORMAT_SPIRV) {
        tInfo.code = kSpirv_composite_comp;
        tInfo.code_size = sizeof(kSpirv_composite_comp);
        tInfo.entrypoint = "main";
        tInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    } else if (nFormats & SDL_GPU_SHADERFORMAT_MSL) {
        tInfo.code = kMsl_composite_comp;
        tInfo.code_size = sizeof(kMsl_composite_comp) - 1;
        tInfo.entrypoint = "main0";
        tInfo.format = SDL_GPU_SHADERFORMAT_MSL;
    } else {
        g = State();
        return false;
    }
    tInfo.num_readonly_storage_buffers = 4;
    tInfo.num_readwrite_storage_buffers = 2;
    tInfo.num_uniform_buffers = 1;
    tInfo.threadcount_x = kTile;
    tInfo.threadcount_y = kTile;
    tInfo.threadcount_z = 1;
    g.pPipeline = SDL_CreateGPUComputePipeline(pDevice, &tInfo);
    if (!g.pPipeline) {
        LogPrintf("D2Gpu composite: no compute pipeline: %s", SDL_GetError());
        g = State();
        return false;
    }
    return true;
}

void GpuCompositeDestroy() {
    if (!g.pDevice) {
        return;
    }
    for (Buffer * p : {&g.tCommands, &g.tBins, &g.tPixels, &g.tTables, &g.tFrame, &g.tWriter}) {
        DropBuffer(*p);
    }
    if (g.pUpload) {
        SDL_ReleaseGPUTransferBuffer(g.pDevice, g.pUpload);
    }
    if (g.pPipeline) {
        SDL_ReleaseGPUComputePipeline(g.pDevice, g.pPipeline);
    }
    g = State();
}

bool GpuCompositeAvailable() {
    return g.pPipeline != nullptr;
}

uint32_t GpuSourceFind(uint64_t nKey) {
    auto it = g.tSourceIndex.find(nKey);
    return it == g.tSourceIndex.end() ? kGpuNone : it->second;
}

uint32_t GpuSourceAdd(uint64_t nKey, const uint16_t * pPixels, uint32_t nCount) {
    uint32_t nFirst = (uint32_t)g.aSource.size();
    g.aSource.insert(g.aSource.end(), pPixels, pPixels + nCount);
    if (g.aSource.size() & 1) {
        g.aSource.push_back(0);  // whole words, so each source starts on one
    }
    g.tSourceIndex[nKey] = nFirst;
    return nFirst;
}

uint32_t GpuSourcePixels() {
    return (uint32_t)g.aSource.size();
}

void GpuSourceReset() {
    g.aSource.clear();
    g.tSourceIndex.clear();
    g.nSourceUploaded = 0;
}

void GpuTablesSet(const uint8_t * pBytes, uint32_t nBytes) {
    g.aTables.assign(pBytes, pBytes + nBytes);
    g.aTables.resize((nBytes + 3) & ~3u, 0);
    g.bTablesDirty = true;
}

uint32_t GpuTablesInline(const uint8_t * pBytes, uint32_t nBytes) {
    uint32_t nOffset = (uint32_t)(g.aTables.size() + g.aInline.size());
    g.aInline.insert(g.aInline.end(), pBytes, pBytes + nBytes);
    g.aInline.resize((g.aInline.size() + 3) & ~(size_t)3, 0);
    return nOffset;
}

bool GpuCompositeFrame(int nWidth, int nHeight, const GpuCommand * pCommands, int nCommands, const uint8_t * pSeed) {
    if (!g.pPipeline || nWidth <= 0 || nHeight <= 0) {
        return false;
    }
    const Uint32 nPixels = (Uint32)nWidth * (Uint32)nHeight;
    const SDL_GPUBufferUsageFlags nRead = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ;
    if (nWidth != g.nWidth || nHeight != g.nHeight || !g.tFrame.pBuffer) {
        DropBuffer(g.tFrame);
        DropBuffer(g.tWriter);
        const SDL_GPUBufferUsageFlags nFrameUsage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ |
                                                    SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE |
                                                    SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        if (!EnsureBuffer(g.tFrame, nPixels * 4, nFrameUsage) || !EnsureBuffer(g.tWriter, nPixels * 4, nFrameUsage)) {
            Fail("no frame buffer");
            return false;
        }
        g.nWidth = nWidth;
        g.nHeight = nHeight;
        g.bFrameNew = true;
    }
    Bin(nWidth, nHeight, pCommands, nCommands);

    // The buffers, grown as needed; a remade source or table buffer is filled again in full.
    bool bPixelsRemade = false, bTablesRemade = false;
    const Uint32 nSourceBytes = (Uint32)(g.aSource.size() * 2);
    const Uint32 nTableBytes = (Uint32)(g.aTables.size() + g.aInline.size());
    bool bOk = EnsureBuffer(g.tCommands, (Uint32)nCommands * sizeof(GpuCommand), nRead) &&
               EnsureBuffer(g.tBins, (Uint32)g.aBins.size() * 4, nRead) &&
               EnsureBuffer(g.tPixels, nSourceBytes, nRead, &bPixelsRemade) &&
               EnsureBuffer(g.tTables, nTableBytes, nRead, &bTablesRemade);
    if (!bOk) {
        Fail("no storage buffers");
        return false;
    }
    if (bPixelsRemade) {
        g.nSourceUploaded = 0;
    }
    if (bTablesRemade) {
        g.bTablesDirty = true;
    }

    // One transfer buffer: commands, bins, new source pixels, tables, the seed or black.
    const Uint32 nCommandBytes = (Uint32)nCommands * sizeof(GpuCommand);
    const Uint32 nBinBytes = (Uint32)g.aBins.size() * 4;
    const Uint32 nNewSourceFrom = g.nSourceUploaded & ~1u;
    const Uint32 nNewSourceBytes = nSourceBytes - nNewSourceFrom * 2;
    const Uint32 nTableFrom = g.bTablesDirty ? 0 : (Uint32)g.aTables.size();
    const Uint32 nTableUpload = nTableBytes - nTableFrom;
    const bool bFill = pSeed || g.bFrameNew;
    const Uint32 nFillBytes = bFill ? nPixels * 4 : 0;
    const Uint32 nTotal = nCommandBytes + nBinBytes + nNewSourceBytes + nTableUpload + nFillBytes;
    if (!EnsureUpload(nTotal)) {
        Fail("no transfer buffer");
        return false;
    }
    Uint8 * pMapped = (Uint8 *)SDL_MapGPUTransferBuffer(g.pDevice, g.pUpload, true);
    if (!pMapped) {
        Fail("cannot map the transfer buffer");
        return false;
    }
    Uint32 nAt = 0;
    const Uint32 nCommandsAt = nAt;
    memcpy(pMapped + nAt, pCommands, nCommandBytes);
    nAt += nCommandBytes;
    const Uint32 nBinsAt = nAt;
    memcpy(pMapped + nAt, g.aBins.data(), nBinBytes);
    nAt += nBinBytes;
    const Uint32 nSourceAt = nAt;
    memcpy(pMapped + nAt, (const Uint8 *)g.aSource.data() + nNewSourceFrom * 2, nNewSourceBytes);
    nAt += nNewSourceBytes;
    const Uint32 nTablesAt = nAt;
    if (nTableFrom < g.aTables.size()) {
        memcpy(pMapped + nAt, g.aTables.data() + nTableFrom, g.aTables.size() - nTableFrom);
        nAt += (Uint32)g.aTables.size() - nTableFrom;
    }
    memcpy(pMapped + nAt, g.aInline.data(), g.aInline.size());
    nAt += (Uint32)g.aInline.size();
    const Uint32 nFillAt = nAt;
    if (bFill) {
        Uint32 * pWords = (Uint32 *)(pMapped + nAt);
        for (Uint32 i = 0; i < nPixels; i++) {
            pWords[i] = pSeed ? pSeed[i] : 0;
        }
    }
    SDL_UnmapGPUTransferBuffer(g.pDevice, g.pUpload);

    SDL_GPUCommandBuffer * pCommandBuffer = SDL_AcquireGPUCommandBuffer(g.pDevice);
    if (!pCommandBuffer) {
        Fail("no command buffer");
        return false;
    }
    SDL_GPUCopyPass * pCopy = SDL_BeginGPUCopyPass(pCommandBuffer);
    UploadRange(pCopy, nCommandsAt, g.tCommands, 0, nCommandBytes);
    UploadRange(pCopy, nBinsAt, g.tBins, 0, nBinBytes);
    UploadRange(pCopy, nSourceAt, g.tPixels, nNewSourceFrom * 2, nNewSourceBytes);
    UploadRange(pCopy, nTablesAt, g.tTables, nTableFrom, nTableUpload);
    UploadRange(pCopy, nFillAt, g.tFrame, 0, nFillBytes);
    SDL_EndGPUCopyPass(pCopy);

    SDL_GPUStorageBufferReadWriteBinding atWrite[2];
    SDL_zero(atWrite);
    atWrite[0].buffer = g.tFrame.pBuffer;
    atWrite[1].buffer = g.tWriter.pBuffer;
    SDL_GPUComputePass * pPass = SDL_BeginGPUComputePass(pCommandBuffer, nullptr, 0, atWrite, 2);
    SDL_BindGPUComputePipeline(pPass, g.pPipeline);
    SDL_GPUBuffer * apRead[4] = {g.tCommands.pBuffer, g.tBins.pBuffer, g.tPixels.pBuffer, g.tTables.pBuffer};
    SDL_BindGPUComputeStorageBuffers(pPass, 0, apRead, 4);
    const Uint32 nTilesX = (Uint32)(nWidth + kTile - 1) / kTile, nTilesY = (Uint32)(nHeight + kTile - 1) / kTile;
    Uint32 anParams[4] = {(Uint32)nWidth, (Uint32)nHeight, nTilesX, 0};
    SDL_PushGPUComputeUniformData(pCommandBuffer, 0, anParams, sizeof(anParams));
    SDL_DispatchGPUCompute(pPass, nTilesX, nTilesY, 1);
    SDL_EndGPUComputePass(pPass);
    if (!SDL_SubmitGPUCommandBuffer(pCommandBuffer)) {
        Fail("submit");
        return false;
    }

    g.nSourceUploaded = (Uint32)g.aSource.size();
    g.bTablesDirty = false;
    g.aInline.clear();
    g.bFrameNew = false;
    return true;
}

bool GpuCompositeRead(uint8_t * pOut) {
    if (!g.pPipeline || !g.tFrame.pBuffer) {
        return false;
    }
    const Uint32 nPixels = (Uint32)g.nWidth * (Uint32)g.nHeight;
    SDL_GPUTransferBufferCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tInfo.size = nPixels * 4;
    SDL_GPUTransferBuffer * pDownload = SDL_CreateGPUTransferBuffer(g.pDevice, &tInfo);
    if (!pDownload) {
        return false;
    }
    SDL_GPUCommandBuffer * pCommandBuffer = SDL_AcquireGPUCommandBuffer(g.pDevice);
    SDL_GPUCopyPass * pCopy = SDL_BeginGPUCopyPass(pCommandBuffer);
    SDL_GPUBufferRegion tSource = {g.tFrame.pBuffer, 0, nPixels * 4};
    SDL_GPUTransferBufferLocation tDest = {pDownload, 0};
    SDL_DownloadFromGPUBuffer(pCopy, &tSource, &tDest);
    SDL_EndGPUCopyPass(pCopy);
    SDL_GPUFence * pFence = SDL_SubmitGPUCommandBufferAndAcquireFence(pCommandBuffer);
    bool bOk = false;
    if (pFence && SDL_WaitForGPUFences(g.pDevice, true, &pFence, 1)) {
        const Uint32 * pWords = (const Uint32 *)SDL_MapGPUTransferBuffer(g.pDevice, pDownload, false);
        if (pWords) {
            for (Uint32 i = 0; i < nPixels; i++) {
                pOut[i] = (uint8_t)pWords[i];
            }
            SDL_UnmapGPUTransferBuffer(g.pDevice, pDownload);
            bOk = true;
        }
    }
    if (pFence) {
        SDL_ReleaseGPUFence(g.pDevice, pFence);
    }
    SDL_ReleaseGPUTransferBuffer(g.pDevice, pDownload);
    return bOk;
}

SDL_GPUBuffer * GpuCompositeWriterBuffer() {
    return g.tWriter.pBuffer;
}

SDL_GPUBuffer * GpuCompositeFrameBuffer(int * pnWidth, int * pnHeight) {
    *pnWidth = g.nWidth;
    *pnHeight = g.nHeight;
    return g.tFrame.pBuffer;
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
