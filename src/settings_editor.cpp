// Dear ImGui is linked only into this short-lived GUI process.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <string>
#include <vector>
#include "version.h"
#include <memory>
#include <cstdio>
#include <chrono>
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"
#include "misc/cpp/imgui_stdlib.h"
#include "settings_win.h"
#include "editor_win.h"
#include "monitor_win.h"
#include "hdr_output.h"
#include "tray.h"
#include "version.h"
#include "diagnostics_win.h"
#include <d2d1.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <iostream>
#include <sstream>
#include <fstream>
#include <cstring>
#include <cstddef>
#include "pacing.h"
#include "shader_source.h"
#include "render_graph.h"
#include "native_shader.h"
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
static HANDLE stopEvent=nullptr;
static void check(HRESULT hr,const char* message){if(FAILED(hr))throw std::runtime_error(std::string(message)+" (HRESULT "+std::to_string(static_cast<unsigned long>(hr))+")");}
#include "embedded_preview.h"
#include "library_win.h"
#include "theme_imgui.h"
#include "diagnostic_imgui.h"
#include "gallery_imgui.h"
#include "editor_layout.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
namespace {
void require(HRESULT hr,const char* message){if(FAILED(hr))throw std::runtime_error(std::string(message)+" (HRESULT "+std::to_string(static_cast<unsigned long>(hr))+")");}
std::wstring wide(const std::string& s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);if(n<=0)return L"Invalid UTF-8 diagnostic";std::wstring w(static_cast<size_t>(n),L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),w.data(),n);return w;}
std::string utf8(const std::wstring& s){return fs::path(s).u8string();}
fs::path app_dir(){std::wstring b(32768,L'\0');DWORD n=GetModuleFileNameW(nullptr,b.data(),static_cast<DWORD>(b.size()));if(!n||n>=b.size())throw std::runtime_error("Cannot find executable directory");b.resize(n);return fs::path(b).parent_path();}
std::wstring quote(const std::wstring& s){std::wstring out=L"\"";size_t slashes=0;for(wchar_t c:s){if(c==L'\\'){++slashes;continue;}if(c==L'\"'){out.append(slashes*2+1,L'\\');out+=c;}else{out.append(slashes,L'\\');out+=c;}slashes=0;}out.append(slashes*2,L'\\');return out+L'\"';}
// Writes the application-owned render target to disk. This never touches the
// desktop: the pixels come from the editor's own WARP backbuffer.
inline void write_png(const swlibrary::fs::path& path,UINT width,UINT height,const unsigned char* bgra,UINT pitch){
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"WIC factory");
    ComPtr<IWICStream> stream;
    require(factory->CreateStream(&stream),"WIC stream");
    require(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE),"WIC stream path");
    ComPtr<IWICBitmapEncoder> encoder;
    require(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder),"WIC png encoder");
    require(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache),"WIC encoder init");
    ComPtr<IWICBitmapFrameEncode> frame;ComPtr<IPropertyBag2> properties;
    require(encoder->CreateNewFrame(&frame,&properties),"WIC frame");
    require(frame->Initialize(properties.Get()),"WIC frame init");
    require(frame->SetSize(width,height),"WIC size");
    WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;
    require(frame->SetPixelFormat(&format),"WIC pixel format");
    std::vector<unsigned char> swapped(size_t(width)*height*4);for(UINT y=0;y<height;++y){const unsigned char* row=bgra+size_t(y)*pitch;unsigned char* out=swapped.data()+size_t(y)*width*4;for(UINT x=0;x<width;++x){out[x*4+0]=row[x*4+2];out[x*4+1]=row[x*4+1];out[x*4+2]=row[x*4+0];out[x*4+3]=row[x*4+3];}}    require(frame->WritePixels(height,width*4,static_cast<UINT>(swapped.size()),swapped.data()),"WIC pixels");
    require(frame->Commit(),"WIC frame commit");
    require(encoder->Commit(),"WIC encoder commit");
}
inline swlibrary::fs::path exportDir;
inline bool tallExport=false;
inline float exportScale=1.f;

struct Appearance {
    swtheme::Preferences prefs;fs::path path;std::string applied;bool light=false;float dpi=0;ImFont* mono=nullptr;ImFont* semibold=nullptr;Clock::time_point nextSystemPoll{};
    static bool system_light(){DWORD value=0,size=sizeof value;return RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS&&value!=0;}
    void setup(HWND hwnd,const fs::path& config,bool custom){path=custom?fs::path(config.wstring()+L".appearance.ini"):swsettings::default_path().parent_path()/L"appearance.ini";std::error_code ec;bool exists=fs::exists(path,ec);if(ec)throw std::runtime_error("Cannot inspect appearance preferences");if(exists)prefs=swtheme::load(path);update(hwnd);}
    void update(HWND hwnd){auto now=Clock::now();if(prefs.theme=="system"&&now>=nextSystemPoll){light=system_light();nextSystemPoll=now+std::chrono::seconds(2);}float nextDpi=static_cast<float>(GetDpiForWindow(hwnd))/96.f;if(nextDpi<=0)nextDpi=1;auto key=swtheme::serialize(prefs)+(prefs.theme=="system"&&light?"light":"dark");if(key!=applied||dpi!=nextDpi){swtheme::apply(prefs,light,nextDpi);applied=std::move(key);dpi=nextDpi;}}
    void fonts(){auto& io=ImGui::GetIO();wchar_t win[MAX_PATH]{};UINT n=GetWindowsDirectoryW(win,MAX_PATH);if(n&&n<MAX_PATH){auto dir=fs::path(win)/L"Fonts";std::error_code ec;auto regular=dir/L"segoeui.ttf";if(fs::is_regular_file(regular,ec))io.FontDefault=io.Fonts->AddFontFromFileTTF(regular.u8string().c_str(),16);ec.clear();auto semiboldFace=dir/L"seguisb.ttf";if(fs::is_regular_file(semiboldFace,ec)){semibold=io.Fonts->AddFontFromFileTTF(semiboldFace.u8string().c_str(),16);swtheme::semiboldFont=semibold;}auto code=dir/L"consola.ttf";ec.clear();if(fs::is_regular_file(code,ec))mono=io.Fonts->AddFontFromFileTTF(code.u8string().c_str(),15);}
        if(!io.FontDefault)io.FontDefault=io.Fonts->AddFontDefault();}
    swtheme::Palette colors()const{return swtheme::palette(prefs,light);}
};
struct Process {HANDLE h=nullptr;std::optional<DWORD> exitCode;~Process(){if(h)CloseHandle(h);}bool running(){if(!h)return false;if(WaitForSingleObject(h,0)==WAIT_TIMEOUT)return true;DWORD result=1;if(!GetExitCodeProcess(h,&result))result=1;exitCode=result;CloseHandle(h);h=nullptr;return false;}
    void launch(const fs::path& exe,const std::wstring& args){if(running())throw std::runtime_error("Previous action is still running");if(!fs::is_regular_file(exe))throw std::runtime_error("Executable not found: "+exe.u8string());auto cmd=quote(exe.wstring())+L" "+args;STARTUPINFOW si{};si.cb=sizeof si;PROCESS_INFORMATION pi{};if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,exe.parent_path().c_str(),&si,&pi))throw std::runtime_error("Cannot launch ShaderWall");CloseHandle(pi.hThread);h=pi.hProcess;exitCode.reset();}
};
// Never creates a file or touches autostart just by opening the window.
struct Editor {
    HWND hwnd;Appearance& appearance;int section=0;fs::path config,dir;bool custom=false,loaded=false;std::optional<std::string> original;swmulti::Config base,draft;
    std::vector<Monitor> displays;std::vector<std::string> descriptions;std::vector<int> hdrStates;
    int selected=-1,available=-1;std::string status;bool error=false;Process start,saver;std::unique_ptr<swpreview::Preview> preview;ID3D11Device* device=nullptr;ID3D11DeviceContext* context=nullptr;fs::path previewPath;bool previewHdr=false;std::optional<std::string> diagnosticText;Clock::time_point diagnosticPoll{};swdiag::History diagnosticHistory;unsigned diagnosticSlot=0;int diagnosticVertices=0;bool diagnosticCollect=true,diagnosticLeaseActive=false;bool closeRequested=false;
    swlibrary::ImportJob importJob;std::vector<swlibrary::Entry> library;bool diagnosticConnected=false;ID3D11ShaderResourceView* headerMark=nullptr;std::vector<std::string> navLabels;bool libraryLoaded=false,libraryPreview=false,importHdr=false;int librarySelected=-1;std::string libraryFilter,importTitle,importSource,importAssets;swgallery::ThumbnailCache galleryCache;int galleryMode=0;
    explicit Editor(HWND w,fs::path p,bool c,ID3D11Device* d,ID3D11DeviceContext* ctx,Appearance& a,bool fixture=false):hwnd(w),appearance(a),config(std::move(p)),dir(app_dir()),custom(c),device(d),context(ctx){if(!fixture)refresh();reload();}
    template<class F> void action(F&& fn){try{fn();error=false;}catch(const std::exception& e){status=e.what();error=true;}}
    bool dirty()const {if(!loaded)return false;try{return swmulti::serialize(base)!=swmulti::serialize(draft);}catch(...){return true;}}
    void reload(){action([&]{auto bytes=sweditor::snapshot(config);swmulti::Config next;
        if(bytes)next=swmulti::parse(*bytes);else if(!custom&&fs::exists(swsettings::default_path()))next=swmulti::migrate(swsettings::load(swsettings::default_path()));
        original=std::move(bytes);base=next;draft=std::move(next);loaded=true;selected=-1;status=original?"Profile loaded.":"No profile yet. Save to create it.";});}
inline std::string edid_monitor_name(const std::wstring& device){
    DISPLAY_DEVICEW mon{};mon.cb=sizeof mon;
    if(!EnumDisplayDevicesW(device.c_str(),0,&mon,EDD_GET_DEVICE_INTERFACE_NAME))return {};
    std::wstring path=mon.DeviceID;const std::wstring prefix=L"\\\\?\\DISPLAY#";
    if(path.rfind(prefix,0)!=0)return {};
    path=path.substr(prefix.size());
    std::vector<std::wstring> parts;size_t start=0;
    for(size_t i=0;i<=path.size();++i)if(i==path.size()||path[i]==L'#'){parts.push_back(path.substr(start,i-start));start=i+1;}
    if(parts.size()<2||parts[0].empty()||parts[1].empty())return {};
    const std::wstring key=L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\"+parts[0]+L"\\"+parts[1]+L"\\Device Parameters";
    HKEY opened=nullptr;
    if(RegOpenKeyExW(HKEY_LOCAL_MACHINE,key.c_str(),0,KEY_READ,&opened)!=ERROR_SUCCESS)return {};
    DWORD size=0,type=0;
    if(RegQueryValueExW(opened,L"EDID",nullptr,&type,nullptr,&size)!=ERROR_SUCCESS||type!=REG_BINARY||size<128){RegCloseKey(opened);return {};}
    std::vector<unsigned char> edid(size);
    const LONG read=RegQueryValueExW(opened,L"EDID",nullptr,&type,edid.data(),&size);
    RegCloseKey(opened);
    if(read!=ERROR_SUCCESS||size<128)return {};
    for(size_t offset:{54u,72u,90u,108u}){
        if(offset+18>size||edid[offset]||edid[offset+1]||edid[offset+3]!=0xFC)continue;
        std::string name;
        for(size_t i=offset+5;i<offset+18;++i){const unsigned char c=edid[i];if(c==0x0A||c==0x00)break;name.push_back(static_cast<char>(c));}
        while(!name.empty()&&(name.back()==' '||name.back()=='\r'||name.back()=='\n'))name.pop_back();
        if(!name.empty())return name;
    }
    return {};
}

    void refresh(){action([&]{displays=monitors();descriptions.clear();hdrStates.clear();available=-1;for(const auto& m:displays){DISPLAY_DEVICEW d{};d.cb=sizeof d;std::string label=edid_monitor_name(m.name);if(label.empty()){DISPLAY_DEVICEW dev{};dev.cb=sizeof dev;if(EnumDisplayDevicesW(m.name.c_str(),0,&dev,0)&&dev.DeviceString[0])label=utf8(dev.DeviceString);}if(label.empty())label=utf8(m.name);int state=-1;try{swhdr::MonitorProbe probe(m.name);state=swhdr::hdr_active(probe.read().ColorSpace)?1:0;}catch(...){}descriptions.push_back(std::move(label));hdrStates.push_back(state);}});}
    int display_index(const swsettings::Settings& s)const{return select_monitor(displays,wide(s.monitor));}
    swsettings::Settings& settings(){return selected<0?draft.defaults:draft.outputs.at(static_cast<size_t>(selected)).settings;}
    std::string profile_label(const swmulti::Profile& p)const{int i=display_index(p.settings);return p.name+"  |  "+(i>=0?descriptions[static_cast<size_t>(i)]:"Disconnected / ambiguous");}
    void save(){action([&]{if(!loaded)throw std::runtime_error("Load a valid profile first");sweditor::validate_paths(draft,config,dir);sweditor::assert_unchanged(config,original);auto bytes=swmulti::serialize(draft);bool live=sweditor::live_compatible(base,draft);swsettings::atomic_save_bytes(config,bytes);original=bytes;base=draft;
        bool signaled=live&&sweditor::notify(config);status=signaled?"Saved; live update requested. See Diagnostics for acknowledgement.":live?"Saved. Launch or restart ShaderWall to use these settings.":"Saved. Structural changes require restarting ShaderWall.";});}
    void browse(swsettings::Settings& s){action([&]{ComPtr<IFileOpenDialog> dlg;require(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)),"Open shader dialog");COMDLG_FILTERSPEC filter[]={{L"ShaderWall shaders",L"*.hlsl;*.glsl;*.json;*.dxbc;*.swp"},{L"All files",L"*.*"}};require(dlg->SetFileTypes(2,filter),"Shader filter");require(dlg->SetOptions(FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_FORCEFILESYSTEM),"Shader dialog options");HRESULT hr=dlg->Show(hwnd);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return;require(hr,"Open shader");ComPtr<IShellItem> item;require(dlg->GetResult(&item),"Selected shader");PWSTR raw=nullptr;require(item->GetDisplayName(SIGDN_FILESYSPATH,&raw),"Shader path");std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> path(raw,CoTaskMemFree);auto p=fs::path(raw);if(!sweditor::supported(p))throw std::runtime_error("Unsupported shader extension");s.shader=p.u8string();status="Shader selected. Preview before saving if desired.";});}
    void launch_preview_path(const fs::path& p,bool hdr,bool fromLibrary){action([&]{if(!sweditor::supported(p)||!fs::is_regular_file(p))throw std::runtime_error("Shader is missing or unsupported");auto candidate=shader_source::prepare(p,stopEvent,hdr,true);auto replacement=std::make_unique<swpreview::Preview>(device,context,candidate,hdr);preview=std::move(replacement);previewPath=p;previewHdr=hdr;libraryPreview=fromLibrary;status="Embedded preview started (320 x 180, up to 5 FPS for 15 seconds).";});}
    void launch_preview(){action([&]{const auto& s=settings();swsettings::validate(s);launch_preview_path(swsettings::resolve_shader(s,config,dir),s.hdr,false);if(error)throw std::runtime_error(status);});}
    void preview_panel(bool fromLibrary=false){if(!preview)return;try{if(libraryPreview!=fromLibrary){preview.reset();return;}if(!fromLibrary){auto p=swsettings::resolve_shader(settings(),config,dir);if(p!=previewPath||settings().hdr!=previewHdr){preview.reset();return;}}preview->tick(Clock::now());}catch(const std::exception& e){status=e.what();error=true;preview.reset();return;}if(preview->frame){float width=std::min((fromLibrary?560.f:320.f)*ImGui::GetStyle().FontScaleDpi*ImGui::GetStyle().FontScaleMain,ImGui::GetContentRegionAvail().x);if(width>1)ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(preview->image.Get())),ImVec2(width,width*180.f/320.f));}ImGui::TextDisabled(previewHdr?"HDR preview tone-mapped to SDR; not a luminance reference.":"SDR preview, reduced resolution.");if(preview->ended)ImGui::TextDisabled("Preview finished; last frame retained.");}
    fs::path library_root()const{return swsettings::default_path().parent_path()/L"library";}
    void select_library(int i){if(i!=librarySelected){preview.reset();librarySelected=i;}}
    void refresh_library(const fs::path& select={}){auto target=select;if(target.empty()&&librarySelected>=0)target=library.at(static_cast<size_t>(librarySelected)).folder;auto next=swlibrary::scan(library_root());library=std::move(next);libraryLoaded=true;galleryCache.clear();librarySelected=-1;preview.reset();for(size_t j=0;j<library.size();++j)if(library[j].folder==target)librarySelected=static_cast<int>(j);}
    std::optional<fs::path> pick_import(bool assets){ComPtr<IFileOpenDialog> dlg;require(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)),"Import file dialog");COMDLG_FILTERSPEC filter[]={{assets?L"Local asset map":L"Wallpaper source",assets?L"*.json":L"*.hlsl;*.glsl;*.json;*.dxbc;*.swp"}};require(dlg->SetFileTypes(1,filter),"Import filter");require(dlg->SetOptions(FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_FORCEFILESYSTEM),"Import options");auto hr=dlg->Show(hwnd);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return std::nullopt;require(hr,"Import selection");ComPtr<IShellItem> item;require(dlg->GetResult(&item),"Selected file");PWSTR raw=nullptr;require(item->GetDisplayName(SIGDN_FILESYSPATH,&raw),"Import path");std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> guard(raw,CoTaskMemFree);return fs::path(raw);}
    void poll_import(){if(!importJob.active())return;try{auto completed=importJob.poll();if(completed){refresh_library(completed->folder);status="Imported into local library. Select Use on profile, then Save to apply.";error=false;}}catch(const std::exception& e){status=e.what();error=true;}}
    void library_panel(bool showTarget=true){
        if(!libraryLoaded)action([&]{refresh_library();});
        if(preview&&!libraryPreview)preview.reset();
        ImGui::TextDisabled("Local library | Browsing never executes shaders.");
        const auto target=selected<0?std::string("Default profile"):draft.outputs.at(static_cast<size_t>(selected)).name;
        if(false&&ImGui::BeginCombo("Target profile",target.c_str())){if(ImGui::Selectable("Default profile",selected<0))selected=-1;for(size_t i=0;i<draft.outputs.size();++i){ImGui::PushID(static_cast<int>(i));if(ImGui::Selectable(draft.outputs[i].name.c_str(),selected==static_cast<int>(i)))selected=static_cast<int>(i);ImGui::PopID();}ImGui::EndCombo();swtheme::combo_chevron();}
        const float toolbarWidth=ImGui::GetContentRegionAvail().x;const float refreshWidth=ImGui::CalcTextSize("Refresh").x+ImGui::GetStyle().FramePadding.x*2;const float modeWidth=150.f*ImGui::GetStyle().FontScaleMain;ImGui::SetNextItemWidth(std::max(120.f,toolbarWidth-refreshWidth-modeWidth-ImGui::GetStyle().ItemSpacing.x*2));ImGui::InputTextWithHint("##library-search","Search titles",&libraryFilter);ImGui::SameLine();ImGui::SetNextItemWidth(modeWidth);const char* modes[]{"All modes","SDR only","HDR only"};ImGui::Combo("##output-filter",&galleryMode,modes,3);swtheme::combo_chevron();ImGui::SameLine();if(ImGui::Button("Refresh"))action([&]{refresh_library();});
        auto indices=swgallery::filtered(library,libraryFilter,static_cast<swgallery::Mode>(galleryMode));ImGui::TextDisabled("%zu of %zu wallpapers",indices.size(),library.size());
        // Prioritize the selected thumbnail, then load only visible cards.
        if(librarySelected>=0&&!preview)(void)swgallery::thumbnail(galleryCache,device,library.at(static_cast<size_t>(librarySelected)).folder);
        const float gridHeight=300.f*ImGui::GetFontSize()/16.f;
        if(ImGui::BeginChild("##library-grid",ImVec2(0,gridHeight),ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar)){
            if(indices.empty())ImGui::TextDisabled(library.empty()?"Import a local wallpaper to get started.":"No wallpapers match this filter.");
            else select_library(swgallery::grid(library,indices,librarySelected,galleryCache,device,appearance.colors()));
        }ImGui::EndChild();
        if(librarySelected>=0){const auto& e=library.at(static_cast<size_t>(librarySelected));ImGui::SeparatorText("Selected wallpaper");ImGui::TextWrapped("%s",e.title.c_str());ImGui::TextDisabled("%s | %s",e.hdr?"HDR / scRGB":"SDR",swlibrary::extension(e.payload).c_str());
            bool compatible=settings().hdr==e.hdr;ImGui::SameLine();const float useWidth=ImGui::CalcTextSize("Use selected profile").x+ImGui::GetStyle().FramePadding.x*2;if(ImGui::GetCursorPosX()+useWidth<ImGui::GetWindowContentRegionMax().x)ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x-useWidth);ImGui::BeginDisabled(!compatible);if(swtheme::primary("Use selected profile",appearance.colors()))action([&]{settings().shader=e.payload.u8string();status="Selected. Save profile to apply.";});ImGui::EndDisabled();
            if(!compatible)ImGui::TextWrapped("Output mode differs from target profile. Change HDR in Wallpapers first.");
            if(ImGui::Button("Preview selected"))launch_preview_path(e.payload,e.hdr,true);
            if(preview&&libraryPreview){ImGui::SameLine();if(ImGui::Button("Close preview"))preview.reset();}
            if(!preview){auto* thumb=swgallery::thumbnail(galleryCache,device,e.folder);float w=std::min(560.f*ImGui::GetFontSize()/16.f,ImGui::GetContentRegionAvail().x);if(thumb&&*thumb&&w>1){ImGui::Image(swgallery::texture_id(*thumb),ImVec2(w,w*180.f/320.f));ImGui::TextDisabled("Saved thumbnail (320 x 180)");}else ImGui::TextDisabled(thumb?"No thumbnail. Preview explicitly to create one.":"Thumbnail loading...");}
            preview_panel(true);bool canCapture=preview&&libraryPreview&&previewPath==e.payload&&preview->frame&&!preview->pending;ImGui::BeginDisabled(!canCapture);if(ImGui::Button("Save preview thumbnail"))action([&]{auto pixels=swlibrary::capture(device,context,preview->image.Get());swsettings::atomic_save_bytes(e.folder/"thumbnail.rgba",pixels);galleryCache.invalidate(e.folder);status="Thumbnail saved.";});ImGui::EndDisabled();
        }
        ImGui::SeparatorText("Import local wallpaper");ImGui::BeginDisabled(importJob.active());
        ImGui::InputText("Source path",&importSource);ImGui::SameLine();if(ImGui::Button("Choose source..."))action([&]{auto p=pick_import(false);if(p){importSource=p->u8string();importTitle=p->stem().u8string();importAssets.clear();importHdr=settings().hdr;}});
        ImGui::InputText("Title",&importTitle);swtheme::toggle("Import as HDR (linear scRGB)",&importHdr,appearance.colors());
        auto lowerSource=swmulti::fold(importSource);bool json=lowerSource.size()>=5&&lowerSource.compare(lowerSource.size()-5,5,".json")==0;if(json){ImGui::InputText("Asset map (optional)",&importAssets);ImGui::SameLine();if(ImGui::Button("Choose map..."))action([&]{auto p=pick_import(true);if(p)importAssets=p->u8string();});ImGui::TextWrapped("For textures/cubemaps select a local asset-map JSON. Paths are relative to that map. No downloads.");}
        if(ImGui::Button("Import to library"))action([&]{auto input=fs::absolute(fs::u8path(importSource));auto assets=json&&!importAssets.empty()?fs::absolute(fs::u8path(importAssets)):fs::path{};importJob.start(library_root(),dir,input,assets,importTitle,importHdr);status="Import running. Offline compilation can take a while.";});ImGui::EndDisabled();
        if(importJob.active()){ImGui::SameLine();if(ImGui::Button("Cancel import")){importJob.cancel();status="Cancelling import...";}}
        ImGui::TextWrapped("HLSL/DXBC/SWP work without Python. GLSL and JSON require the import tools and configured compilers. Imported JSON is packaged with its local textures; GLSL is compiled to DXBC.");
    }
    void diagnostics_panel(){diagnosticVertices=0;auto now=Clock::now();
        if(now>=diagnosticPoll){diagnosticPoll=now+std::chrono::seconds(1);if(diagnosticCollect)(void)swdiag::request(config);auto packet=swdiag::read_packet(config);if(packet){diagnosticText=std::move(packet->text);diagnosticHistory.ingest(packet->frame);diagnosticLeaseActive=packet->frame.collecting==1;}else diagnosticText.reset();}
        auto tick=GetTickCount64();auto palette=appearance.colors();bool connected=diagnosticText&&diagnosticHistory.last&&tick>=diagnosticHistory.last&&tick-diagnosticHistory.last<=5000;diagnosticConnected=connected;
        auto current=[&](unsigned i){const auto& h=diagnosticHistory.series[i];return !h.empty()&&h.back().tick==diagnosticHistory.last;};
        if(!connected)ImGui::TextColored(swtheme::color(palette.muted),"%s","Not connected");
        if(connected){if(!current(diagnosticSlot))for(unsigned i=0;i<swdiag::maxOutputs;++i)if(current(i)){diagnosticSlot=i;break;}
            if(current(diagnosticSlot)){ImGui::SetNextItemWidth(-1);if(ImGui::BeginCombo("##diagnostic-monitor",diagnosticHistory.series[diagnosticSlot].back().row.label)){for(unsigned i=0;i<swdiag::maxOutputs;++i)if(current(i)){ImGui::PushID(static_cast<int>(i));if(ImGui::Selectable(diagnosticHistory.series[i].back().row.label,i==diagnosticSlot))diagnosticSlot=i;ImGui::PopID();}ImGui::EndCombo();swtheme::combo_chevron();}}}
        if(swtheme::toggle("Collect GPU timing",&diagnosticCollect,palette))diagnosticPoll={};
        if(connected){ImGui::TextDisabled("%s",diagnosticLeaseActive?"Timing collection active":"Timing collection inactive / waiting");if(current(diagnosticSlot))diagnosticVertices=swdiag::graphs(diagnosticHistory,diagnosticSlot,tick,palette);}
        else ImGui::TextWrapped("No fresh diagnostics from an eligible multi-monitor session. Launch ShaderWall with this profile to view measurements.");
        if(ImGui::CollapsingHeader("Measurement details")){ImGui::TextWrapped("One-second snapshots. Accent = measured/mean; muted = target/peak. Missing samples appear as gaps. GPU execution excludes desktop composition. CPU draw-start interval is not scanout timing. Extra timing collection expires automatically when this page is closed, minimised, or collection is disabled.");if(diagnosticText){if(appearance.mono)ImGui::PushFont(appearance.mono,15);ImGui::TextWrapped("%s",diagnosticText->c_str());if(appearance.mono)ImGui::PopFont();}}
        if(ImGui::Button("Retry saved live update"))action([&]{if(dirty())throw std::runtime_error("Save or discard edits first");status=sweditor::notify(config)?"Live update requested.":"No eligible engine for this profile.";});ImGui::SameLine();if(ImGui::Button("Clear history")){diagnosticHistory.clear();diagnosticPoll={};}
    }

    void launch(){action([&]{if(!original||dirty())throw std::runtime_error("Save the profile before launching");HANDLE owner=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\ShaderWall.DesktopOwner");if(owner){CloseHandle(owner);throw std::runtime_error("ShaderWall is already running. Exit it from the tray before restarting.");}if(!custom)start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet");else start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet --config "+quote(config.wstring()));status="Launch requested. See session.log for engine diagnostics.";});}
    void autostart(bool enable){action([&]{if(custom)throw std::runtime_error("Autostart uses the default profile only");if(enable){if(!original||dirty())throw std::runtime_error("Save default profile before enabling autostart");auto exe=dir/L"ShaderWallStartup.exe";if(!fs::is_regular_file(exe))throw std::runtime_error("Missing startup launcher");swtray::set_startup(swmulti::startup_command(exe.wstring()),true);}else swtray::set_startup(L"",false);status=enable?"Start at sign-in enabled.":"Start at sign-in disabled.";});}
    void monitor_settings(){
        auto& s=settings();
        ImGui::PushID(selected);
        ImGui::SetNextItemWidth(-(ImGui::CalcTextSize("Browse...").x+ImGui::GetStyle().FramePadding.x*2+ImGui::GetStyle().ItemSpacing.x));
        ImGui::InputTextWithHint("##shader","Built-in (automatic SDR / HDR)",&s.shader);ImGui::SameLine();
        if(ImGui::Button("Browse..."))browse(s);
        if(ImGui::Button("Built-in shader"))s.shader.clear();ImGui::SameLine();
        if(ImGui::Button("Preview 15s"))launch_preview();
        if(preview){ImGui::SameLine();if(ImGui::Button("Close preview"))preview.reset();}
        swtheme::toggle("HDR output (linear scRGB)",&s.hdr,appearance.colors());
        int idx=selected<0?-1:display_index(s);
        if(s.hdr&&idx>=0&&static_cast<size_t>(idx)<hdrStates.size()&&hdrStates[static_cast<size_t>(idx)]!=1)ImGui::TextColored(swtheme::color(appearance.colors().warning),"HDR not active on this display.");
        float fps=static_cast<float>(s.fps),scale=static_cast<float>(s.scale*100);
        if(swtheme::labeled_slider("Maximum FPS",&fps,1,60,"%.1f FPS"))s.fps=fps;
        if(swtheme::labeled_slider("Render resolution",&scale,10,100,"%.0f%%"))s.scale=scale/100.;
        ImGui::PopID();
    }
    int output_for_display(int di)const{for(size_t i=0;i<draft.outputs.size();++i)if(display_index(draft.outputs[i].settings)==di)return static_cast<int>(i);return -1;}
    void ensure_output(int di,int& oi){if(oi>=0)return;const auto& m=displays.at(static_cast<size_t>(di));
        if(m.id.empty())throw std::runtime_error("Display identity is unavailable");
        oi=sweditor::add(draft,utf8(m.id));selected=oi;}
    const char* runtime_state(int di)const{
        auto index=static_cast<unsigned>(di);
        if(index<diagnosticHistory.series.size()&&!diagnosticHistory.series[index].empty())
            return swdiag::state_name(diagnosticHistory.series[index].back().row.state);
        return "Not reported";}
    void display_page(int di){
        if(di<0||static_cast<size_t>(di)>=displays.size())return;
        const auto& m=displays.at(static_cast<size_t>(di));
        int oi=output_for_display(di);
        const auto& d=descriptions[static_cast<size_t>(di)];
        const int hdr=static_cast<size_t>(di)<hdrStates.size()?hdrStates[static_cast<size_t>(di)]:-1;
        ImGui::TextDisabled("%dx%d  |  %s  |  %s",
            static_cast<int>(m.area.right-m.area.left),static_cast<int>(m.area.bottom-m.area.top),
            hdr==1?"HDR capable":hdr==0?"SDR only":"HDR unknown",runtime_state(di));
        if(oi<0)ImGui::TextWrapped("Using the defaults for new displays. Changing a setting creates a profile for this display.");
        ImGui::Separator();
        selected=oi;
        library_panel(false);
        if(ImGui::CollapsingHeader("Monitor settings",ImGuiTreeNodeFlags_DefaultOpen)){
            if(oi<0){if(ImGui::Button("Add this display to the profile"))action([&]{ensure_output(di,oi);status="Display added. Save to apply.";});}
            else monitor_settings();
        }
        if(ImGui::CollapsingHeader("Shader parameters"))
            ImGui::TextDisabled("This shader exposes no parameters.");
        if(ImGui::CollapsingHeader("Diagnostics"))diagnostics_panel();
    }
    void library_page(){selected=draft.outputs.empty()?-1:0;library_panel(false);preview_panel();}
    void general_page(){
        selected=-1;
        general();
        performance();
        if(ImGui::CollapsingHeader("Default settings for new displays",ImGuiTreeNodeFlags_DefaultOpen)){
            if(ImGui::Button("Edit defaults")){status="Defaults are edited by changing a display that has no profile.";}
            ImGui::TextDisabled("Displays without a profile inherit these defaults.");
        }
        if(ImGui::CollapsingHeader("Appearance"))appearance_panel();
        if(ImGui::CollapsingHeader("System diagnostics",ImGuiTreeNodeFlags_DefaultOpen))diagnostics_panel();
    }
    void outputs(){
        ImGui::SeparatorText("Displays");bool all=draft.all;if(swtheme::toggle("Manage all connected displays",&all,appearance.colors())){action([&]{auto next=draft;next.all=all;swmulti::validate(next);draft=std::move(next);});}
        ImGui::TextDisabled("Display profile");
        const auto profile=selected<0?std::string("Defaults for new / unconfigured displays"):profile_label(draft.outputs.at(static_cast<size_t>(selected)));
        ImGui::SetNextItemWidth(-1);if(ImGui::BeginCombo("##display-profile",profile.c_str())){if(ImGui::Selectable("Defaults for new / unconfigured displays",selected<0))selected=-1;for(size_t i=0;i<draft.outputs.size();++i){ImGui::PushID(static_cast<int>(i));auto name=profile_label(draft.outputs[i]);if(ImGui::Selectable(name.c_str(),selected==static_cast<int>(i)))selected=static_cast<int>(i);ImGui::PopID();}ImGui::EndCombo();swtheme::combo_chevron();}
        ImGui::Separator();if(ImGui::Button("Refresh displays"))refresh();ImGui::SameLine();ImGui::TextDisabled("%zu detected",displays.size());
        const char* name=available>=0&&static_cast<size_t>(available)<descriptions.size()?descriptions[static_cast<size_t>(available)].c_str():"Choose a connected display";
        ImGui::SetNextItemWidth(std::max(1.f,ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize("Add override").x-ImGui::GetStyle().FramePadding.x*2-ImGui::GetStyle().ItemSpacing.x));if(ImGui::BeginCombo("##available",name)){for(size_t i=0;i<displays.size();++i){ImGui::PushID(static_cast<int>(i));if(ImGui::Selectable(descriptions[i].c_str(),available==static_cast<int>(i)))available=static_cast<int>(i);ImGui::PopID();}ImGui::EndCombo();swtheme::combo_chevron();}
        ImGui::SameLine();bool eligible=available>=0&&static_cast<size_t>(available)<displays.size();ImGui::BeginDisabled(!eligible);
        if(ImGui::Button("Add override")){action([&]{const auto& m=displays.at(static_cast<size_t>(available));if(m.id.empty()||select_monitor(displays,m.id)!=available)throw std::runtime_error("Display identity is ambiguous");if(std::any_of(draft.outputs.begin(),draft.outputs.end(),[&](const auto& p){return display_index(p.settings)==available;}))throw std::runtime_error("Display already has a profile");selected=static_cast<int>(sweditor::add(draft,utf8(m.id)));});}ImGui::EndDisabled();
        if(selected>=0){if(settings().monitor=="primary"&&ImGui::Button("Pin current primary display")){action([&]{int i=select_monitor(displays,L"primary");if(i<0||displays[static_cast<size_t>(i)].id.empty()||select_monitor(displays,displays[static_cast<size_t>(i)].id)!=i)throw std::runtime_error("Primary display identity is ambiguous");auto next=draft;next.outputs[static_cast<size_t>(selected)].settings.monitor=utf8(displays[static_cast<size_t>(i)].id);swmulti::validate(next);draft=std::move(next);});}
            if(ImGui::Button("Use defaults for this display"))sweditor::reset_override(draft,static_cast<size_t>(selected));ImGui::SameLine();if(ImGui::Button("Remove override"))action([&]{sweditor::remove(draft,static_cast<size_t>(selected));selected=-1;});}
        monitor_settings();
        preview_panel();ImGui::TextWrapped("HLSL, GLSL, JSON, DXBC and SWP. Multipass JSON must be packed first. GLSL requires the offline compiler tools.");
    }
    void performance(){ImGui::SeparatorText("Adapter budget");bool shared=draft.adapterBudget>0;if(swtheme::toggle("Shared budget per GPU adapter",&shared,appearance.colors()))draft.adapterBudget=shared?50:0;if(shared){float cap=static_cast<float>(draft.adapterBudget);if(swtheme::labeled_slider("Adapter budget",&cap,1,1000,"%.0f ms/s"))draft.adapterBudget=cap;ImGui::TextWrapped("Shared by active animated wallpapers on each adapter. Changes require restart.");}ImGui::SeparatorText("Monitor policy");auto& s=settings();ImGui::TextWrapped("Editing %s. Workload suspension is automatic and global if enabled by any profile.",selected<0?"defaults":draft.outputs[static_cast<size_t>(selected)].name.c_str());ImGui::PushID(selected);swtheme::toggle("Suspend during games and competing GPU workloads",&s.pauseGpu,appearance.colors());swtheme::toggle("Pause this monitor when covered",&s.pause,appearance.colors());swtheme::toggle("Recover desktop attachment automatically",&s.recovery,appearance.colors());bool enabled=s.gpuBudget>0;if(swtheme::toggle("Adaptive GPU budget",&enabled,appearance.colors()))s.gpuBudget=enabled?50:0;if(enabled){float budget=static_cast<float>(s.gpuBudget);if(swtheme::labeled_slider("GPU budget",&budget,1,1000,"%.0f ms/s"))s.gpuBudget=budget;}ImGui::TextWrapped("GPU budget is measured shader execution time per output, not board utilisation. Static shaders already render once.");if(ImGui::CollapsingHeader("Advanced compatibility overrides")){swtheme::toggle("Also pause on fullscreen / presentation",&s.pauseFullscreen,appearance.colors());ImGui::InputText("Optional process names",&s.pauseApps);ImGui::TextDisabled("Not required for automatic workload suspension.");}ImGui::PopID();}
    void general(){ImGui::SeparatorText("Engine and startup");ImGui::BeginDisabled(!original.has_value()||dirty()||start.running());if(ImGui::Button("Launch ShaderWall"))launch();ImGui::EndDisabled();ImGui::TextWrapped("If already running, exit from the tray and launch again to apply structural changes.");
        ImGui::BeginDisabled(custom||!original.has_value()||dirty());if(ImGui::Button("Enable start at sign-in"))autostart(true);ImGui::EndDisabled();ImGui::SameLine();ImGui::BeginDisabled(custom);if(ImGui::Button("Disable start at sign-in"))autostart(false);ImGui::EndDisabled();
        ImGui::Separator();if(ImGui::Button("Screensaver settings"))action([&]{saver.launch(dir/L"ShaderWall.scr",L"/c");status="Screensaver configuration requested.";});if(ImGui::Button("Open session log"))action([&]{auto p=swsettings::default_path().parent_path()/L"session.log";if(!fs::is_regular_file(p))throw std::runtime_error("No quiet-session log yet");if(reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd,L"open",p.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)throw std::runtime_error("Cannot open session log");});ImGui::TextWrapped("Profile: %s",config.u8string().c_str());}
    std::optional<fs::path> pick_theme(bool write){ComPtr<IFileDialog> dlg;if(write)require(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)),"Export appearance dialog");else require(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)),"Import appearance dialog");COMDLG_FILTERSPEC filter[]={{L"ShaderWall appearance",L"*.ini"}};require(dlg->SetFileTypes(1,filter),"Appearance filter");require(dlg->SetDefaultExtension(L"ini"),"Appearance extension");require(dlg->SetOptions(FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|(write?FOS_OVERWRITEPROMPT:FOS_FILEMUSTEXIST)),"Appearance options");auto hr=dlg->Show(hwnd);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return std::nullopt;require(hr,"Appearance selection");ComPtr<IShellItem> item;require(dlg->GetResult(&item),"Appearance file");PWSTR raw=nullptr;require(item->GetDisplayName(SIGDN_FILESYSPATH,&raw),"Appearance path");std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> guard(raw,CoTaskMemFree);return fs::path(raw);}
    void appearance_panel(){auto& p=appearance.prefs;ImGui::SeparatorText("Theme");const char* current=p.theme=="system"?"Follow Windows light / dark":swtheme::preset(p.theme).name;
        if(ImGui::BeginCombo("Palette",current)){if(ImGui::Selectable("Follow Windows light / dark",p.theme=="system"))p.theme="system";for(const auto& t:swtheme::presets){if(ImGui::Selectable(t.name,p.theme==t.id))p.theme=t.id;}ImGui::EndCombo();swtheme::combo_chevron();}
        swtheme::toggle("Custom accent",&p.customAccent,appearance.colors());ImGui::BeginDisabled(!p.customAccent);auto rgb=swtheme::color(p.accent);float v[]{rgb.x,rgb.y,rgb.z};if(ImGui::ColorEdit3("Accent",v,ImGuiColorEditFlags_NoInputs))p.accent=(static_cast<swtheme::RGB>(std::lround(v[0]*255))<<16)|(static_cast<swtheme::RGB>(std::lround(v[1]*255))<<8)|static_cast<swtheme::RGB>(std::lround(v[2]*255));ImGui::EndDisabled();
        ImGui::TextDisabled("Accent contrast is adjusted automatically on controls.");auto c=appearance.colors();const swtheme::RGB swatches[]{c.background,c.surface,c.control,c.accent,c.text};for(int i=0;i<5;++i){if(i)ImGui::SameLine();ImGui::PushID(i);ImGui::ColorButton("##swatch",swtheme::color(swatches[i]),ImGuiColorEditFlags_NoTooltip|ImGuiColorEditFlags_NoPicker,ImVec2(ImGui::GetFrameHeight()*1.8f,ImGui::GetFrameHeight()));ImGui::PopID();}
        ImGui::SeparatorText("Spacing and typography");swtheme::toggle("Compact controls",&p.compact,appearance.colors());float scale=static_cast<float>(p.scale);if(swtheme::labeled_slider("UI scale",&scale,.85f,1.5f,"%.2fx"))p.scale=scale;ImGui::TextWrapped("Appearance changes are live. Save appearance to keep them for the next launch. Wallpaper settings are not changed.");
        if(swtheme::primary("Save appearance",c))action([&]{swsettings::atomic_save_bytes(appearance.path,swtheme::serialize(p));status="Appearance saved.";});ImGui::SameLine();if(ImGui::Button("Reset appearance"))p=swtheme::Preferences{};
        if(ImGui::Button("Import appearance..."))action([&]{auto f=pick_theme(false);if(f){auto next=swtheme::load(*f);p=std::move(next);status="Appearance imported. Save appearance to persist.";}});ImGui::SameLine();if(ImGui::Button("Export appearance..."))action([&]{auto f=pick_theme(true);if(f){std::error_code ec;if(fs::equivalent(*f,config,ec)||fs::absolute(*f).lexically_normal()==fs::absolute(config).lexically_normal())throw std::runtime_error("Choose a different file from your wallpaper profile");swsettings::atomic_save_bytes(*f,swtheme::serialize(p));status="Appearance exported.";}});
    }
    void draw(){galleryCache.begin_frame();poll_import();auto* viewport=ImGui::GetMainViewport();ImGui::SetNextWindowPos(viewport->WorkPos);ImGui::SetNextWindowSize(viewport->WorkSize);ImGui::Begin("ShaderWall settings",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
        auto palette=appearance.colors();if(headerMark){ImGui::Image(reinterpret_cast<ImTextureID>(headerMark),ImVec2(20,20));ImGui::SameLine();}ImGui::PushFont(appearance.semibold,24);ImGui::TextUnformatted("ShaderWall");ImGui::PopFont();ImGui::SameLine();swdiag::right_caption(SW_VERSION_LABEL);ImGui::Spacing();
                auto scale=ImGui::GetFontSize()/16.f;auto& st=ImGui::GetStyle();
        // Primary navigation: one tab per connected display, then General.
        navLabels.clear();navLabels.reserve(displays.size()+2);
        navLabels.push_back("General");
        for(size_t i=0;i<displays.size();++i)navLabels.push_back(descriptions[i].empty()?utf8(displays[i].name):descriptions[i]);
        navLabels.push_back("Library");
        const int tabCount=static_cast<int>(navLabels.size());
        if(section<0||section>=tabCount)section=tabCount-1;
        auto layout=swlayout::workspace(ImGui::GetContentRegionAvail().x,ImGui::GetContentRegionAvail().y,scale,ImGui::GetFrameHeight(),ImGui::GetFrameHeight(),st.ItemSpacing.y);
        if(!layout.sidebar){ImGui::SetNextItemWidth(-1);if(ImGui::BeginCombo("##sections",navLabels[static_cast<size_t>(section)].c_str())){for(int i=0;i<tabCount;++i)if(ImGui::Selectable(navLabels[static_cast<size_t>(i)].c_str(),section==i))section=i;ImGui::EndCombo();swtheme::combo_chevron();}}
        if(layout.sidebar&&ImGui::BeginChild("##navigation",ImVec2(layout.navWidth,layout.bodyHeight),ImGuiChildFlags_None)){for(int i=0;i<tabCount;++i){const bool active=section==i;const float h=ImGui::GetFrameHeight()+4.f*scale;const ImVec2 pos=ImGui::GetCursorScreenPos();const float w=ImGui::GetContentRegionAvail().x;auto* dl=ImGui::GetWindowDrawList();const bool hot=ImGui::IsMouseHoveringRect(pos,ImVec2(pos.x+w,pos.y+h));if(active)dl->AddRectFilled(pos,ImVec2(pos.x+w,pos.y+h),ImGui::GetColorU32(swtheme::color(palette.control)),h*0.5f);else if(hot)dl->AddRectFilled(pos,ImVec2(pos.x+w,pos.y+h),ImGui::GetColorU32(swtheme::color(palette.surface)),h*0.5f);ImGui::PushID(i);ImGui::PushStyleColor(ImGuiCol_Header,ImVec4(0,0,0,0));ImGui::PushStyleColor(ImGuiCol_HeaderHovered,ImVec4(0,0,0,0));ImGui::PushStyleColor(ImGuiCol_HeaderActive,ImVec4(0,0,0,0));ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(0,0,0,0));if(ImGui::Selectable("##nav",active,ImGuiSelectableFlags_None,ImVec2(w,h)))section=i;ImGui::PopStyleColor(4);ImGui::PopID();const ImVec2 ts=ImGui::CalcTextSize(navLabels[static_cast<size_t>(i)].c_str());const ImU32 glyph=ImGui::GetColorU32(swtheme::color(active?palette.accent:palette.muted));const float gx=pos.x+15.f*scale,gy=pos.y+h*0.5f,gs=4.5f*scale;if(i<static_cast<int>(displays.size())){dl->AddRect(ImVec2(gx-gs,gy-gs*.72f),ImVec2(gx+gs,gy+gs*.72f),glyph,1.5f,0,1.3f);}else{dl->AddCircle(ImVec2(gx,gy),gs,glyph,12,1.3f);dl->AddCircleFilled(ImVec2(gx,gy),gs*.45f,glyph);}dl->AddText(ImVec2(pos.x+30.f*scale,pos.y+(h-ts.y)*0.5f),ImGui::GetColorU32(swtheme::color(active?palette.accent:palette.text)),navLabels[static_cast<size_t>(i)].c_str());ImGui::Dummy(ImVec2(0,2.f*scale));}ImGui::EndChild();ImGui::SameLine();}
        if(ImGui::BeginChild("##content",ImVec2(0,layout.bodyHeight),ImGuiChildFlags_None)){
            ImGui::PushFont(appearance.semibold,24);ImGui::TextUnformatted(navLabels[static_cast<size_t>(section)].c_str());ImGui::PopFont();
            if(section>0&&section<tabCount-1){ImGui::SameLine();swdiag::right_caption(runtime_state(section-1));}
            else {ImGui::SameLine();swdiag::right_caption(diagnosticConnected?"Connected":"Disconnected");}
            ImGui::Spacing();
            galleryCache.begin_frame();
            if(section==tabCount-1)galleryCache.clear();
            if(section==0)general_page();else if(section==tabCount-1)library_page();else display_page(section-1);
        }
        ImGui::EndChild();
        ImGui::Separator();bool modified=dirty();const std::string summary=error?"Action failed":loaded&&modified?(sweditor::live_compatible(base,draft)?"Unsaved changes - live update available":"Unsaved changes - restart required"):status;const auto statusColor=error?palette.error:modified?palette.warning:palette.muted;const float actions=ImGui::CalcTextSize("Reload from disk").x+ImGui::CalcTextSize("Save profile").x+st.FramePadding.x*4+st.ItemSpacing.x;const float detailsWidth=ImGui::CalcTextSize("Details").x+st.FramePadding.x*2+st.ItemSpacing.x;const float statusWidth=std::max(1.f,ImGui::GetContentRegionAvail().x-actions-detailsWidth-st.ItemSpacing.x*2);ImGui::AlignTextToFramePadding();if(ImGui::BeginChild("##status-line",ImVec2(statusWidth,ImGui::GetFrameHeight()),ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)){ImGui::AlignTextToFramePadding();ImGui::TextColored(swtheme::color(statusColor),"%s",summary.c_str());}ImGui::EndChild();ImGui::SameLine();if(ImGui::Button("Details"))ImGui::OpenPopup("Status details");ImGui::SameLine();if(ImGui::Button("Reload from disk")){if(modified)ImGui::OpenPopup("Discard changes?");else reload();}ImGui::SameLine();ImGui::BeginDisabled(!loaded||(!modified&&original.has_value()));if(swtheme::primary("Save profile",palette))save();ImGui::EndDisabled();if(ImGui::BeginPopupModal("Discard changes?",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){ImGui::TextUnformatted("Discard unsaved edits and reload the profile?");if(ImGui::Button("Discard")){reload();ImGui::CloseCurrentPopup();}ImGui::SameLine();if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();ImGui::EndPopup();}
        ImGui::SetNextWindowSize(ImVec2(480*scale,260*scale),ImGuiCond_Appearing);if(ImGui::BeginPopupModal("Status details",nullptr,ImGuiWindowFlags_NoSavedSettings)){if(ImGui::BeginChild("##message",ImVec2(0,-ImGui::GetFrameHeightWithSpacing()),ImGuiChildFlags_None)){ImGui::TextWrapped("%s",summary.c_str());if(summary!=status)ImGui::TextWrapped("%s",status.c_str());}ImGui::EndChild();if(ImGui::Button("Close"))ImGui::CloseCurrentPopup();ImGui::EndPopup();}ImGui::End();
    }

};
// Private directory and app-owned WARP surface; no user library access.
void library_self_test(ID3D11Device* d,ID3D11DeviceContext* c,bool offline){
    auto root=fs::temp_directory_path()/fs::u8path("ShaderWall-library-"+swlibrary::new_id());if(!fs::create_directory(root))throw std::runtime_error("Cannot create private library test directory");struct Clean{fs::path p;~Clean(){std::error_code ec;fs::remove_all(p,ec);}} clean{root};
    auto source=root/L"source.hlsl";swlibrary::write(source,"void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}");shader_source::Handle stop(CreateEventW(nullptr,TRUE,FALSE,nullptr));if(!stop.h)throw std::runtime_error("Library test event creation failed");auto e=swlibrary::import_wallpaper(root/L"library",app_dir(),source,{},"Test wallpaper",false,stop.h);if(swlibrary::scan(root/L"library").size()!=1)throw std::runtime_error("Library import missing");
    auto loaded=shader_source::prepare(e.payload,stop.h);swpreview::Preview p(d,c,loaded,false);p.tick(Clock::now());auto pixels=swlibrary::capture(d,c,p.image.Get());if(pixels.size()!=swlibrary::thumbBytes||static_cast<unsigned char>(pixels[0])!=255||pixels[1]!=0||pixels[2]!=0||static_cast<unsigned char>(pixels[3])!=255)throw std::runtime_error("Thumbnail readback mismatch");swsettings::atomic_save_bytes(e.folder/L"thumbnail.rgba",pixels);auto thumb=swlibrary::load_thumbnail(d,e.folder);if(swlibrary::capture(d,c,thumb.Get())!=pixels)throw std::runtime_error("Thumbnail upload mismatch");
    {swgallery::ThumbnailCache cache;cache.begin_frame();auto* first=swgallery::thumbnail(cache,d,e.folder);if(!first||!*first||swlibrary::capture(d,c,first->Get())!=pixels)throw std::runtime_error("Gallery cache pixel mismatch");auto* missing=swgallery::thumbnail(cache,d,root/L"missing");if(!missing||*missing)throw std::runtime_error("Gallery negative cache mismatch");cache.invalidate(e.folder);if(swgallery::thumbnail(cache,d,e.folder)!=first)throw std::runtime_error("Gallery invalidation released a current-frame texture");cache.begin_frame();auto* refreshed=swgallery::thumbnail(cache,d,e.folder);if(!refreshed||!*refreshed||swlibrary::capture(d,c,refreshed->Get())!=pixels)throw std::runtime_error("Gallery refresh pixel mismatch");}
    swlibrary::write(source,"not a shader");bool rejected=false;try{(void)swlibrary::import_wallpaper(root/L"library",app_dir(),source,{},"Invalid",false,stop.h);}catch(const std::exception&){rejected=true;}if(!rejected||swlibrary::scan(root/L"library").size()!=1)throw std::runtime_error("Failed import committed an entry");SetEvent(stop.h);rejected=false;try{(void)swlibrary::import_wallpaper(root/L"library",app_dir(),source,{},"Cancelled",false,stop.h);}catch(const std::exception&){rejected=true;}if(!rejected||swlibrary::scan(root/L"library").size()!=1)throw std::runtime_error("Cancelled import committed an entry");
    if(offline){ResetEvent(stop.h);auto dir=app_dir();auto glsl=swlibrary::import_wallpaper(root/L"library",dir,dir/L"shaders"/L"static-gradient.glsl",{},"GLSL",false,stop.h);if(swlibrary::extension(glsl.payload)!=".dxbc")throw std::runtime_error("GLSL import did not produce DXBC");auto graph=swlibrary::import_wallpaper(root/L"library",dir,dir/L"fixtures"/L"graph.json",dir/L"fixtures"/L"assets.json","Graph",false,stop.h);auto pkg=swp::parse(swlibrary::read(graph.payload,swp::MaxPackage));if(pkg.passes.size()!=5||pkg.assets.empty()||pkg.hdr)throw std::runtime_error("JSON import did not preserve graph/assets");rejected=false;try{(void)swlibrary::import_wallpaper(root/L"library",dir,dir/L"fixtures"/L"graph.json",{},"Missing assets",false,stop.h);}catch(const std::exception& ex){rejected=std::string(ex.what()).find("Missing local asset mapping")!=std::string::npos;}if(!rejected||swlibrary::scan(root/L"library").size()!=3)throw std::runtime_error("Missing asset import did not fail cleanly");}

}
// Hidden WARP validation: actual shared renderer, preview target and transaction failure.
void preview_self_test(ID3D11Device* d,ID3D11DeviceContext* c){
    auto sample=[&](ID3D11ShaderResourceView* view){ComPtr<ID3D11Resource> resource;view->GetResource(&resource);ComPtr<ID3D11Texture2D> texture,staging;require(resource.As(&texture),"preview resource");D3D11_TEXTURE2D_DESC td{};texture->GetDesc(&td);td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;td.MiscFlags=0;require(d->CreateTexture2D(&td,nullptr,&staging),"preview staging");c->CopyResource(staging.Get(),texture.Get());D3D11_MAPPED_SUBRESOURCE map{};require(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&map),"preview readback");std::array<unsigned char,4> pixel{};std::memcpy(pixel.data(),map.pData,4);c->Unmap(staging.Get(),0);return pixel;};
    shader_source::Loaded source{shader_source::Kind::Hlsl,"void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}",{}};
    {swpreview::Preview p(d,c,source,false);p.tick(Clock::now());if(sample(p.image.Get())!=std::array<unsigned char,4>{255,0,0,255})throw std::runtime_error("SDR preview pixel mismatch");auto* old=p.renderer->ps.Get();bool rejected=false;try{p.renderer->load_text("not a shader");}catch(const std::exception&){rejected=true;}if(!rejected||p.renderer->ps.Get()!=old||!p.renderer->cadence.presented||p.renderer->needs_frame())throw std::runtime_error("Invalid replacement altered live shader");p.renderer->load_text("void mainImage(out float4 c,float2 p){c=float4(0,1,0,1);}");if(!p.renderer->needs_frame())throw std::runtime_error("Replacement did not rearm static draw");p.renderer->render({320,180,1,0,0,0,{0,0}});c->OMSetRenderTargets(0,nullptr,nullptr);if(sample(p.image.Get())!=std::array<unsigned char,4>{0,255,0,255})throw std::runtime_error("Replacement pixel mismatch");}
    {source.source="void mainImage(out float4 c,float2 p){c=float4(1,4,-0.25,1);}";swpreview::Preview p(d,c,source,true);p.tick(Clock::now());auto pixel=sample(p.image.Get());if(pixel[0]<187||pixel[0]>189||pixel[1]<230||pixel[1]>232||pixel[2]!=0||pixel[3]!=255)throw std::runtime_error("HDR preview tone mapping mismatch");}
}
struct Gui {Appearance appearance;HWND hwnd=nullptr;ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;ComPtr<IDXGISwapChain> swap;ComPtr<ID3D11RenderTargetView> rt;bool imgui=false,win=false,dx=false,testing=false;UINT resizeW=0,resizeH=0;bool close=false;swgallery::ThumbnailCache fixtureGallery;Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mark;Editor* editor=nullptr;
    void target(){ComPtr<ID3D11Texture2D> back;require(swap->GetBuffer(0,IID_PPV_ARGS(&back)),"GUI backbuffer");require(dev->CreateRenderTargetView(back.Get(),nullptr,&rt),"GUI render target");}
    void load_mark(){auto info=FindResourceW(nullptr,MAKEINTRESOURCEW(SW_MARK_ID),RT_RCDATA);if(!info)return;const DWORD size=SizeofResource(nullptr,info);auto* bytes=static_cast<const unsigned char*>(LoadResource(nullptr,info));if(!bytes||size<32u*32u*4u)return;D3D11_TEXTURE2D_DESC d{};d.Width=32;d.Height=32;d.MipLevels=1;d.ArraySize=1;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;D3D11_SUBRESOURCE_DATA initial{bytes,32u*4u,0};ComPtr<ID3D11Texture2D> texture;if(FAILED(dev->CreateTexture2D(&d,&initial,&texture)))return;dev->CreateShaderResourceView(texture.Get(),nullptr,&mark);}void init(HWND window,bool test){hwnd=window;testing=test;DXGI_SWAP_CHAIN_DESC d{};d.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.BufferDesc.Width=0;d.BufferDesc.Height=0;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=2;d.OutputWindow=hwnd;d.Windowed=TRUE;d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        HRESULT hr=D3D11CreateDeviceAndSwapChain(nullptr,test?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,&swap,&dev,nullptr,&ctx);if(!test&&FAILED(hr)){swap.Reset();dev.Reset();ctx.Reset();hr=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,&swap,&dev,nullptr,&ctx);}require(hr,"Settings D3D11 device");target();IMGUI_CHECKVERSION();ImGui::CreateContext();imgui=true;auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;appearance.fonts();appearance.update(hwnd);win=ImGui_ImplWin32_Init(hwnd);if(!win)throw std::runtime_error("ImGui Win32 init failed");dx=ImGui_ImplDX11_Init(dev.Get(),ctx.Get());if(!dx)throw std::runtime_error("ImGui DX11 init failed");}
    void frame(bool test,bool layoutTest=false){if(resizeW&&resizeH){ctx->OMSetRenderTargets(0,nullptr,nullptr);rt.Reset();require(swap->ResizeBuffers(0,resizeW,resizeH,DXGI_FORMAT_UNKNOWN,0),"Settings resize");resizeW=resizeH=0;target();}appearance.update(hwnd);if(!mark&&dev)load_mark();ImGui_ImplDX11_NewFrame();ImGui_ImplWin32_NewFrame();ImGui::NewFrame();swgallery::ThumbnailCache testGallery;if(test&&!layoutTest){ImGui::SetNextWindowPos(ImVec2(10,10));ImGui::SetNextWindowSize(ImVec2(440,480));ImGui::Begin("Private validation");ImGui::TextUnformatted("ShaderWall settings");bool enabled=true;swtheme::toggle("Adaptive performance",&enabled,appearance.colors());ImGui::BeginDisabled();swtheme::toggle("Disabled option",&enabled,appearance.colors());ImGui::EndDisabled();swtheme::primary("Apply",appearance.colors());swdiag::History history;swdiag::Frame metric;metric.pid=1;metric.session=1;metric.count=1;metric.tick=1000;metric.rows[0].fps=20;metric.rows[0].target=20;metric.rows[0].gpuMean=.02;metric.rows[0].gpuMax=.03;metric.rows[0].gpuSamples=10;metric.rows[0].state=swdiag::State::Rendering;history.ingest(metric);metric.tick=2000;metric.rows[0].fps=0;metric.rows[0].state=swdiag::State::Static;history.ingest(metric);if(ImGui::BeginChild("##test-charts",ImVec2(0,230),ImGuiChildFlags_None)){swdiag::graphs(history,0,2000,appearance.colors());}ImGui::EndChild();
        fixtureGallery.begin_frame();std::vector<swlibrary::Entry> cards{{L"gallery-test-a",L"wallpaper.hlsl","Test ## literal",false},{L"gallery-test-b",L"wallpaper.swp","HDR test",true}};D3D11_TEXTURE2D_DESC testDesc{};testDesc.Width=1;testDesc.Height=1;testDesc.MipLevels=1;testDesc.ArraySize=1;testDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;testDesc.SampleDesc.Count=1;testDesc.Usage=D3D11_USAGE_IMMUTABLE;testDesc.BindFlags=D3D11_BIND_SHADER_RESOURCE;const unsigned char texel[]{255,0,0,255};D3D11_SUBRESOURCE_DATA initial{texel,4,0};ComPtr<ID3D11Texture2D> testTexture;swgallery::Thumb testView;require(dev->CreateTexture2D(&testDesc,&initial,&testTexture),"Gallery test texture");require(dev->CreateShaderResourceView(testTexture.Get(),nullptr,&testView),"Gallery test view");(void)testGallery.get(cards[0].folder,[&](const auto&){return testView;});(void)testGallery.get(cards[1].folder,[](const auto&){return swgallery::Thumb{};});if(ImGui::BeginChild("##test-gallery",ImVec2(0,230),ImGuiChildFlags_Borders)){(void)swgallery::grid(cards,{0,1},0,testGallery,dev.Get(),appearance.colors());}ImGui::EndChild();ImGui::End();}else {editor->headerMark=mark.Get();editor->draw();}ImGui::Render();auto bg=swtheme::color(appearance.colors().background);float clear[4]{bg.x,bg.y,bg.z,1};auto* r=rt.Get();ctx->OMSetRenderTargets(1,&r,nullptr);ctx->ClearRenderTargetView(r,clear);ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());if(!test){auto result=swap->Present(1,0);require(result,"Settings present");}}
    ~Gui(){if(dx)ImGui_ImplDX11_Shutdown();if(win)ImGui_ImplWin32_Shutdown();if(imgui)ImGui::DestroyContext();}
};
Gui* gui=nullptr;
LRESULT CALLBACK wnd(HWND w,UINT m,WPARAM a,LPARAM b){if(gui&&gui->imgui&&ImGui_ImplWin32_WndProcHandler(w,m,a,b))return TRUE;switch(m){case WM_SIZE:if(gui&&a!=SIZE_MINIMIZED){gui->resizeW=LOWORD(b);gui->resizeH=HIWORD(b);if(gui->imgui&&gui->swap&&!gui->testing)gui->frame(false);}return 0;case WM_GETMINMAXINFO:{auto* p=reinterpret_cast<MINMAXINFO*>(b);p->ptMinTrackSize={640,500};return 0;}case WM_DPICHANGED:{auto* r=reinterpret_cast<RECT*>(b);SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);return 0;}case WM_CLOSE:if(gui){if(gui->editor&&gui->editor->dirty()){const int answer=MessageBoxW(w,L"Save changes before closing?",L"ShaderWall",MB_YESNOCANCEL|MB_ICONQUESTION);if(answer==IDCANCEL)return 0;if(answer==IDYES){try{gui->editor->save();}catch(const std::exception&){MessageBoxW(w,L"Could not save the profile. The window stays open.",L"ShaderWall",MB_OK|MB_ICONERROR);return 0;}}}gui->close=true;}return 0;case WM_DESTROY:PostQuitMessage(0);return 0;}return DefWindowProcW(w,m,a,b);}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int){
    bool test=false,offlineTest=false;HWND hwnd=nullptr;int code=0;HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);if(FAILED(com))return 1;
    try{shader_source::Handle cancel(CreateEventW(nullptr,TRUE,FALSE,nullptr));if(!cancel.h)throw std::runtime_error("Cannot create preview cancellation event");stopEvent=cancel.h;int argc=0;LPWSTR* raw=CommandLineToArgvW(GetCommandLineW(),&argc);if(!raw)throw std::runtime_error("Cannot parse settings arguments");std::unique_ptr<wchar_t*,decltype(&LocalFree)> args(raw,LocalFree);bool custom=false;fs::path config;for(int i=1;i<argc;++i){std::wstring a=raw[i];if((a==L"--self-test"||a==L"--self-test-import")&&argc==2){test=true;offlineTest=a==L"--self-test-import";}else if(a==L"--export-pages"&&i+1<argc){test=true;exportDir=swlibrary::fs::absolute(raw[++i]);}else if(a==L"--tall"&&argc>=2){tallExport=true;}else if(a==L"--ui-scale"&&i+1<argc){exportScale=static_cast<float>(_wtof(raw[++i]));}else if(a==L"--config"&&!custom&&i+1<argc){config=fs::absolute(raw[++i]);custom=true;}else throw std::runtime_error("Expected --config FILE, --self-test or --self-test-import");}if(!custom&&!test)config=swsettings::default_path().parent_path()/L"multi.ini";
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);Gui state;gui=&state;WNDCLASSW wc{};wc.lpfnWndProc=wnd;wc.hInstance=instance;wc.lpszClassName=L"ShaderWallSettingsWindow";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(SW_ICON_ID));if(!wc.hIcon)wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);if(!RegisterClassW(&wc))throw std::runtime_error("Cannot register settings window");hwnd=CreateWindowExW(0,wc.lpszClassName,L"ShaderWall Settings",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,940,780,nullptr,nullptr,instance,nullptr);if(!hwnd)throw std::runtime_error("Cannot create settings window");state.init(hwnd,test);
        if(test){if(!exportDir.empty()){RECT framed{0,0,940,tallExport?1345:780};AdjustWindowRect(&framed,WS_OVERLAPPEDWINDOW,FALSE);SetWindowPos(hwnd,nullptr,0,0,framed.right-framed.left,framed.bottom-framed.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);}auto probe=fs::temp_directory_path()/(L"ShaderWall-event-selftest-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L".ini");HANDLE event=CreateEventW(nullptr,FALSE,FALSE,sweditor::event_name(probe).c_str());if(!event)throw std::runtime_error("Hidden profile event creation failed");bool notified=sweditor::notify(probe)&&WaitForSingleObject(event,0)==WAIT_OBJECT_0&&WaitForSingleObject(event,0)==WAIT_TIMEOUT;CloseHandle(event);if(!notified)throw std::runtime_error("Hidden profile notification failed");
            {swdiag::Publisher publisher(probe);publisher.publish("private diagnostic fixture");auto data=swdiag::read(probe);if(!data||*data!="private diagnostic fixture"||swdiag::read(probe.wstring()+L".other"))throw std::runtime_error("Diagnostics mapping failed");publisher.publish(std::string(swdiag::capacity+1,'x'));if(swdiag::read(probe)!=data)throw std::runtime_error("Diagnostics bounds failure");}if(swdiag::read(probe))throw std::runtime_error("Diagnostics mapping survived publisher");{swdiag::Publisher publisher(probe);swdiag::RequestLease lease(probe);swdiag::Frame f;f.pid=1;f.session=123;f.count=1;f.rows[0].fps=15;f.rows[0].target=20;publisher.publish("structured",f);auto packet=swdiag::read_packet(probe);if(!packet||!swdiag::valid(packet->frame)||packet->frame.rows[0].fps!=15||lease.active()||swdiag::request(probe.wstring()+L".other")||!swdiag::request(probe)||!lease.active())throw std::runtime_error("Structured diagnostics/request test failed");}if(swdiag::request(probe))throw std::runtime_error("Diagnostics request survived engine");preview_self_test(state.dev.Get(),state.ctx.Get());std::fprintf(stderr,"EXPORT DIR: %s\n",exportDir.empty()?"(none)":exportDir.u8string().c_str());std::fflush(stderr);if(exportDir.empty())library_self_test(state.dev.Get(),state.ctx.Get(),offlineTest);swtheme::Preferences themeCheck;themeCheck.scale=1.25;swtheme::apply(themeCheck,false,1.5f);auto padding=ImGui::GetStyle().FramePadding;swtheme::apply(themeCheck,false,1.5f);if(ImGui::GetStyle().FramePadding.x!=padding.x||ImGui::GetStyle().FramePadding.y!=padding.y||ImGui::GetStyle().FontScaleDpi!=1.5f||ImGui::GetStyle().FontScaleMain!=1.25f)throw std::runtime_error("Appearance scale accumulated");state.appearance.applied.clear();for(const auto& t:swtheme::presets){state.appearance.prefs.theme=t.id;state.frame(true);if(ImGui::GetDrawData()->TotalVtxCount<=0)throw std::runtime_error("Theme produced no vertices");}state.appearance.prefs=swtheme::Preferences{};state.frame(true);state.frame(true);if(ImGui::GetDrawData()->TotalVtxCount<=0)throw std::runtime_error("Hidden GUI produced no vertices");
            ComPtr<ID3D11Texture2D> back,staging;require(state.swap->GetBuffer(0,IID_PPV_ARGS(&back)),"Hidden GUI backbuffer");D3D11_TEXTURE2D_DESC d{};back->GetDesc(&d);d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.MiscFlags=0;require(state.dev->CreateTexture2D(&d,nullptr,&staging),"Hidden GUI staging texture");state.ctx->OMSetRenderTargets(0,nullptr,nullptr);state.ctx->CopyResource(staging.Get(),back.Get());D3D11_MAPPED_SUBRESOURCE map{};require(state.ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map),"Hidden GUI readback");const auto* bytes=static_cast<const unsigned char*>(map.pData);bool different=false;for(UINT y=0;y<d.Height&&!different;++y)for(UINT x=0;x<d.Width;++x){const auto* pixel=bytes+size_t(y)*map.RowPitch+size_t(x)*4;if(pixel[0]!=bytes[0]||pixel[1]!=bytes[1]||pixel[2]!=bytes[2]){different=true;break;}}state.ctx->Unmap(staging.Get(),0);if(!different)throw std::runtime_error("Hidden GUI rendered only clear colour");require(state.dev->GetDeviceRemovedReason(),"Hidden GUI device");
            // Exercise the actual editor layout, not just isolated widgets. The fixture never
            // enumerates real displays, starts an engine, requests timing, or saves a profile.
            {if(!exportDir.empty()){std::ofstream seeded(probe,std::ios::binary);seeded<<"version=2\nmode=independent\n[defaults]\nshader=\nfps=20\nscale=0.5\nhdr=false\npause=true\nrecovery=true\n""\n[monitor:Dell S3225QC]\ndevice=\\\\?\\DISPLAY#DELD1B9#5&11551abe&0&UID4352#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}\nfps=20\nhdr=true\n""\n[monitor:Spectrum One]\ndevice=\\\\?\\DISPLAY#EVE0001#5&11551abe&0&UID4357#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}\nfps=15\n";}Editor fixture(hwnd,probe,true,state.dev.Get(),state.ctx.Get(),state.appearance,true);state.editor=&fixture;fixture.diagnosticPoll=Clock::time_point::max();fixture.diagnosticCollect=false;fixture.diagnosticText="Synthetic diagnostics fixture";swdiag::Frame f;f.pid=1;f.session=1;f.count=1;const char label[]="Fixture display";std::memcpy(f.rows[0].label,label,sizeof label);f.rows[0].fps=20;f.rows[0].target=20;f.rows[0].gpuMean=.024;f.rows[0].gpuMax=.03;f.rows[0].gpuSamples=10;f.rows[0].intervalMean=50;f.rows[0].intervalMax=51;f.rows[0].intervalSamples=10;f.rows[0].state=swdiag::State::Rendering;f.tick=GetTickCount64();if(!fixture.diagnosticHistory.ingest(f))throw std::runtime_error("Layout fixture invalid");
                for(int page:{0,1,static_cast<int>(fixture.displays.size())}){fixture.section=page;for(int i=0;i<3;++i)state.frame(true,true);if(ImGui::GetDrawData()->TotalVtxCount<=0||(page==4&&fixture.diagnosticVertices<=0))throw std::runtime_error("Editor layout generated no chart/page geometry");}if(!exportDir.empty()){swlibrary::fs::create_directories(exportDir);state.appearance.prefs.scale=std::clamp<double>(exportScale,.85,1.5);state.appearance.applied.clear();fixture.displays=monitors();fixture.descriptions.clear();for(const auto& m:fixture.displays){auto n=fixture.edid_monitor_name(m.name);fixture.descriptions.push_back(n.empty()?utf8(m.name):n);}fixture.library=swlibrary::scan(exportDir/L"library-fixture");fixture.libraryLoaded=true;fixture.librarySelected=fixture.library.empty()?-1:0;std::fprintf(stderr,"LIB entries=%u\n",(unsigned)fixture.library.size());std::fflush(stderr);fixture.diagnosticHistory.clear();const uint64_t nowTick=GetTickCount64();const uint64_t start=nowTick-119000;for(int s=0;s<120;++s){swdiag::Frame h;h.pid=1;h.session=1;h.count=1;h.tick=start+uint64_t(s)*1000u;const char hn[]="Dell S3225QC";std::memcpy(h.rows[0].label,hn,sizeof hn);const bool suspended=(s>=54&&s<69);h.rows[0].fps=suspended?0.f:19.6f+0.4f*((s%7)/6.f);h.rows[0].target=20;h.rows[0].gpuMean=suspended?-1.0:0.021f+0.004f*((s%5)/4.f);h.rows[0].gpuMax=suspended?-1.0:0.03f;h.rows[0].gpuSamples=suspended?0u:10u;h.rows[0].intervalMean=suspended?-1.0:50.5f+0.6f*((s%3)/2.f);h.rows[0].intervalMax=suspended?-1.0:52.f;h.rows[0].intervalSamples=suspended?0u:10u;h.rows[0].configured=20;h.rows[0].state=suspended?swdiag::State::GlobalPause:swdiag::State::Rendering;if(!fixture.diagnosticHistory.ingest(h))throw std::runtime_error("Export history fixture invalid");}const int libraryTab=static_cast<int>(fixture.displays.size())+1;for(int page:tallExport?std::vector<int>{1}:std::vector<int>{0,1,2,libraryTab}){fixture.section=page;for(int i=0;i<3;++i)state.frame(true,true);ComPtr<ID3D11Texture2D> shot;require(state.swap->GetBuffer(0,IID_PPV_ARGS(&shot)),"Export backbuffer");D3D11_TEXTURE2D_DESC sd{};shot->GetDesc(&sd);sd.Usage=D3D11_USAGE_STAGING;sd.BindFlags=0;sd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;sd.MiscFlags=0;ComPtr<ID3D11Texture2D> stage;require(state.dev->CreateTexture2D(&sd,nullptr,&stage),"Export staging");state.ctx->OMSetRenderTargets(0,nullptr,nullptr);state.ctx->CopyResource(stage.Get(),shot.Get());D3D11_MAPPED_SUBRESOURCE map{};require(state.ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&map),"Export map");const char* name=page==0?(tallExport?"page-general-tall.png":"page-general.png"):page==libraryTab?"page-library.png":page==1?"page-display-1.png":"page-display-2.png";write_png(exportDir/name,sd.Width,sd.Height,static_cast<const unsigned char*>(map.pData),map.RowPitch);state.ctx->Unmap(stage.Get(),0);}}state.editor=nullptr;}
        }
        else {Editor model(hwnd,config,custom,state.dev.Get(),state.ctx.Get(),state.appearance);try{state.appearance.setup(hwnd,config,custom);}catch(const std::exception& e){model.status=std::string("Appearance preferences ignored: ")+e.what();model.error=true;}state.editor=&model;ShowWindow(hwnd,SW_SHOWNORMAL);UpdateWindow(hwnd);while(!state.close){MSG msg;bool activity=false;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT){state.close=true;break;}activity=true;TranslateMessage(&msg);DispatchMessageW(&msg);}if(state.close)break;if(!IsIconic(hwnd))state.frame(false);else {model.preview.reset();model.galleryCache.clear();}DWORD delay=IsIconic(hwnd)?500:(activity?16:100);if(MsgWaitForMultipleObjectsEx(0,nullptr,delay,QS_ALLINPUT,MWMO_INPUTAVAILABLE)==WAIT_FAILED)throw std::runtime_error("Settings message wait failed");}state.editor=nullptr;}
        gui=nullptr;DestroyWindow(hwnd);hwnd=nullptr;
    }catch(const std::exception& e){gui=nullptr;if(hwnd)DestroyWindow(hwnd);if(!test)MessageBoxW(nullptr,wide(e.what()).c_str(),L"ShaderWall Settings",MB_OK|MB_ICONERROR);else {OutputDebugStringA(e.what());std::fprintf(stderr,"SELFTEST: %s\n",e.what());std::fflush(stderr);}code=1;}
    CoUninitialize();return code;
}
