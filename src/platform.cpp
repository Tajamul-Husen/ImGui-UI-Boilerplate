#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>

#include <d3d11.h>
#include <dxgi1_3.h>
#include <dxgidebug.h>
#include <shobjidl.h>
#include <wincodec.h>

#pragma comment(lib, "User32")
#pragma comment(lib, "d3d11")
#pragma comment(lib, "dxgi")
#pragma comment(lib, "dxguid")
#pragma comment(lib, "ole32")
#pragma comment(lib, "windowscodecs")

#include <imgui.h>
#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>

#include "platform.h"


#define HR(hr) ASSERT(SUCCEEDED(hr))

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

struct PlatformState
{
    int width;
    int height;
    const char *title = NULL;
    HWND window_h = NULL;
    HINSTANCE instance_h = NULL;
    const char *window_class_name = NULL;
    bool running = false;
    bool vsync = true;

    void (*on_init)(void) = NULL;
    void (*on_render)(void) = NULL;
    void (*on_event)(Event *) = NULL;
    void (*on_cleanup)(void) = NULL;
};

struct PlatformInputState
{
    int keys[256];    // NOTE: Released-0, Pressed-1
    int mouse_btn[4]; // NOTE: LeftBtn-0, MiddleBtn-1, RightBtn-2
    MousePosition mouse_pos;
    MousePosition prev_mouse_pos;
};

struct RendererState
{
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGISwapChain1 *swapChain;
    ID3D11RenderTargetView *rtView = NULL;
};

PlatformState platform_state;
PlatformInputState platform_input_state;
RendererState renderer_state;


void platform_open_file_dialog(char* filepath, size_t size)
{
    IFileOpenDialog *pFileOpen;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, (void **)&pFileOpen);

    if (SUCCEEDED(hr))
    {
        COMDLG_FILTERSPEC file_types[] = {{L"All Files", L"*.*"}};
        pFileOpen->SetFileTypes(ARRAYSIZE(file_types), file_types);

        // Show the Open dialog box.
        hr = pFileOpen->Show(NULL);

        if (SUCCEEDED(hr))
        {
            IShellItem *pItem;
            hr = pFileOpen->GetResult(&pItem);
            if (SUCCEEDED(hr))
            {
                PWSTR pszFilePath;
                hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);

                // Display the file name to the user.
                if (SUCCEEDED(hr))
                {
                    int buf_size = WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, NULL, 0, NULL, NULL);
                    if(buf_size > size)
                    {
                        MessageBoxA(NULL, "Filepath size exceeded more than the provided size in file dialog!", "Error", MB_OK | MB_ICONERROR);
                        CoTaskMemFree(pszFilePath);
                        ExitProcess(1);
                    };

                    int result = WideCharToMultiByte(CP_UTF8, 0, pszFilePath, -1, filepath, buf_size, NULL, NULL);
                    if (result == 0) 
                    {
                        MessageBoxA(NULL, "Failed to convert utf16 to utf8 while opening file dialog!", "Error", MB_OK | MB_ICONERROR);
                        CoTaskMemFree(pszFilePath);
                        ExitProcess(1);
                    };

                    CoTaskMemFree(pszFilePath);
                }
                pItem->Release();
            }
        }
        else if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        {
            // User cancelled dialog
        }

        pFileOpen->Release();
    }
};

void platform_read_file(Buffer *file_buf, const char *filepath)
{
    HANDLE file_handle = CreateFileA(filepath, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (file_handle != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER file_size;
        if (GetFileSizeEx(file_handle, &file_size))
        {
            DWORD size = (DWORD)file_size.QuadPart;
            char *buf = (char *)VirtualAlloc(NULL, (SIZE_T)size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);

            DWORD bytes_read;
            if (ReadFile(file_handle, buf, size, &bytes_read, 0) && bytes_read == size)
            {
                file_buf->data = buf;
                file_buf->size = size;
            };
        };

        CloseHandle(file_handle);
    };
};

void platform_file_free(Buffer *file_buf)
{
    if (file_buf->data)
    {
        VirtualFree(file_buf->data, 0, MEM_FREE);
        file_buf->data = NULL;
        file_buf->size = 0;
    };
};

void platform_load_texture(Texture *texture, const char *filepath)
{
    IWICImagingFactory *wic_factory = NULL;

    HR(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_factory)));

    wchar_t buf[1024];
    int buf_size = MultiByteToWideChar(CP_UTF8, 0, filepath, -1, NULL, 0);
    if(buf_size > 1024)
    {
        MessageBoxA(NULL, "Filepath size exceeded more than 1024 bytes!", "Error", MB_OK | MB_ICONERROR);
        ExitProcess(1);
    };

    int result = MultiByteToWideChar(CP_UTF8, 0, filepath, -1, buf, buf_size);
    if (result == 0) 
    {
        MessageBoxA(NULL, "Failed to convert utf8 to utf16 while loading texture!", "Error", MB_OK | MB_ICONERROR);
        ExitProcess(1);
    };

    IWICBitmapDecoder *decoder = NULL;
    HR(wic_factory->CreateDecoderFromFilename(buf, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder));

    IWICBitmapFrameDecode *frame = NULL;
    HR(decoder->GetFrame(0, &frame));

    WICPixelFormatGUID pixel_format;
    HR(frame->GetPixelFormat(&pixel_format));

    DXGI_FORMAT dxgi_format = DXGI_FORMAT_UNKNOWN;
    WICPixelFormatGUID convert_format;
    UINT bpp = 0; // bitsPerPixel

    // Basic format mapping
    if (pixel_format == GUID_WICPixelFormatBlackWhite ||
        pixel_format == GUID_WICPixelFormat2bppGray ||
        pixel_format == GUID_WICPixelFormat4bppGray ||
        pixel_format == GUID_WICPixelFormat8bppGray)
    {
        dxgi_format = DXGI_FORMAT_R8_UNORM;
        convert_format = GUID_WICPixelFormat8bppGray;
        bpp = 8;
    }
    else if (pixel_format == GUID_WICPixelFormat24bppRGB ||
             pixel_format == GUID_WICPixelFormat24bppBGR ||
             pixel_format == GUID_WICPixelFormat32bppRGB ||
             pixel_format == GUID_WICPixelFormat32bppBGR)
    {
        dxgi_format = DXGI_FORMAT_B8G8R8X8_UNORM;
        convert_format = GUID_WICPixelFormat32bppBGR;
        bpp = 32;
    }
    else if (pixel_format == GUID_WICPixelFormat32bppBGRA)
    {
        dxgi_format = DXGI_FORMAT_B8G8R8A8_UNORM;
        convert_format = GUID_WICPixelFormat32bppBGRA;
        bpp = 32;
    }
    else
    {
        // fallback convert to RGBA
        dxgi_format = DXGI_FORMAT_R8G8B8A8_UNORM;
        convert_format = GUID_WICPixelFormat32bppRGBA;
        bpp = 32;
    }

    IWICBitmapSource *bitmap_source = NULL;

    if (!IsEqualGUID(convert_format, pixel_format))
    {
        IWICFormatConverter *converter = nullptr;
        HR(wic_factory->CreateFormatConverter(&converter));
        HR(converter->Initialize(
            frame,
            convert_format,
            WICBitmapDitherTypeNone,
            NULL,
            0.0f,
            WICBitmapPaletteTypeCustom));

        HR(converter->QueryInterface(&bitmap_source));
        converter->Release();
    }
    else
    {
        HR(frame->QueryInterface(&bitmap_source));
    };

    bool v_flip = false;
    if (v_flip)
    {
        IWICBitmapFlipRotator *flip;
        HR(wic_factory->CreateBitmapFlipRotator(&flip));
        HR(flip->Initialize(bitmap_source, WICBitmapTransformFlipVertical));
        bitmap_source->Release();

        HR(flip->QueryInterface(&bitmap_source));
        flip->Release();
    };

    UINT width, height;
    HR(bitmap_source->GetSize(&width, &height));

    size_t row_pitch = width * (bpp / 8);
    size_t image_size = row_pitch * height;
    unsigned char *image_data = (unsigned char *)VirtualAlloc(NULL, (SIZE_T)(image_size), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);

    HR(bitmap_source->CopyPixels(NULL, (UINT)row_pitch, (UINT)(image_size), image_data));

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = dxgi_format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init_data = {};
    init_data.pSysMem = image_data; // Your RGBA data
    init_data.SysMemPitch = (UINT)row_pitch;

    ID3D11Texture2D *texture2d = NULL;
    HR(renderer_state.device->CreateTexture2D(&desc, &init_data, &texture2d));

    ID3D11ShaderResourceView *texture_view = NULL;
    HR(renderer_state.device->CreateShaderResourceView(texture2d, NULL, &texture_view));

    texture->id = texture_view;
    texture->width = width;
    texture->height = height;

    texture2d->Release();
    bitmap_source->Release();
    frame->Release();
    decoder->Release();
    wic_factory->Release();

    VirtualFree(image_data, 0, MEM_FREE);
};

void platform_release_texture(Texture *texture)
{
    ID3D11ShaderResourceView *trv = (ID3D11ShaderResourceView *)texture->id;
    if (trv)
    {
        trv->Release();
        texture->id = NULL;
        texture->width = 0;
        texture->height = 0;
    };
};

bool platform_key_up(KeyCode code)
{
    return (platform_input_state.keys[code] == 0);
};

bool platform_key_down(KeyCode code)
{
    return (platform_input_state.keys[code] == 1);
};

bool platform_mouse_btn_up(MouseCode code)
{
    return (platform_input_state.mouse_btn[code] == 0);
};

bool platform_mouse_btn_down(MouseCode code)
{
    return (platform_input_state.mouse_btn[code] == 1);
};

void platform_get_mouse_pos(MousePosition *mouse_pos)
{
    mouse_pos->x = platform_input_state.mouse_pos.x;
    mouse_pos->y = platform_input_state.mouse_pos.y;
};

void platform_get_prev_mouse_pos(MousePosition *mouse_pos)
{
    mouse_pos->x = platform_input_state.prev_mouse_pos.x;
    mouse_pos->y = platform_input_state.prev_mouse_pos.y;
};

HWND platform_get_window_handle()
{
    return platform_state.window_h;
};

void platform_get_window_size(int *new_width, int *new_height)
{
    RECT rect;
    GetClientRect(platform_state.window_h, &rect);
    (*new_width) = rect.right - rect.left;
    (*new_height) = rect.bottom - rect.top;
};

void platform_shutdown()
{
    platform_state.running = false;
};

static void d3d11_init()
{
    // Create D3D11 device & context
    UINT flags = D3D11_CREATE_DEVICE_DEBUG;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, &renderer_state.device, NULL, &renderer_state.context);
    if (FAILED(hr))
    {
        MessageBoxA(0, "Failed to create d3d11 device and context!", "Error", MB_OK | MB_ICONERROR);
        ExitProcess(1);
    };

#ifdef DEBUG
    // For debug builds
    ID3D11InfoQueue *info;
    HR(renderer_state.device->QueryInterface<ID3D11InfoQueue>(&info));
    info->GetBreakOnSeverity(D3D11_MESSAGE_SEVERITY_CORRUPTION);
    info->GetBreakOnSeverity(D3D11_MESSAGE_SEVERITY_ERROR);
    info->Release();

    IDXGIInfoQueue *dxgiInfo;
    HR(DXGIGetDebugInterface1(0, IID_IDXGIInfoQueue, (void **)&dxgiInfo));
    dxgiInfo->SetBreakOnSeverity(DXGI_DEBUG_ALL, DXGI_INFO_QUEUE_MESSAGE_SEVERITY_CORRUPTION, TRUE);
    dxgiInfo->SetBreakOnSeverity(DXGI_DEBUG_ALL, DXGI_INFO_QUEUE_MESSAGE_SEVERITY_ERROR, TRUE);
    dxgiInfo->Release();
#endif

    // create DXGI swap chain
    // ======================

    // get DXGI device from D3D11 device
    IDXGIDevice *dxgiDevice;
    HR(renderer_state.device->QueryInterface<IDXGIDevice>(&dxgiDevice));

    // get DXGI adapter from DXGI device
    IDXGIAdapter *dxgiAdapter;
    HR(dxgiDevice->GetAdapter(&dxgiAdapter));

    // get DXGI factory from DXGI adapter
    IDXGIFactory2 *factory;
    HR(dxgiAdapter->GetParent(IID_IDXGIFactory2, (void **)&factory));

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_NONE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    HR(factory->CreateSwapChainForHwnd(renderer_state.device, platform_state.window_h, &desc, NULL, NULL, &renderer_state.swapChain));
    HR(factory->MakeWindowAssociation(platform_state.window_h, DXGI_MWA_NO_ALT_ENTER));

    factory->Release();
    dxgiAdapter->Release();
    dxgiDevice->Release();
};

static void d3d11_cleanup()
{
    if (renderer_state.rtView)
        renderer_state.rtView->Release();
    if (renderer_state.context)
        renderer_state.context->Release();
    if (renderer_state.device)
        renderer_state.device->Release();
    if (renderer_state.swapChain)
        renderer_state.swapChain->Release();
};

static void imgui_dockspace_init()
{
    static bool opt_fullscreen = true;
    static bool opt_padding = false;
    static ImGuiDockNodeFlags dockspace_flags = ImGuiDockNodeFlags_None;

    // We are using the ImGuiWindowFlags_NoDocking flag to make the parent window not dockable into,
    // because it would be confusing to have two docking targets within each others.
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking;
    if (opt_fullscreen)
    {
        const ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::SetNextWindowViewport(viewport->ID);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        window_flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
        window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
    }
    else
    {
        dockspace_flags &= ~ImGuiDockNodeFlags_PassthruCentralNode;
    }

    // When using ImGuiDockNodeFlags_PassthruCentralNode, DockSpace() will render our background
    // and handle the pass-thru hole, so we ask Begin() to not render a background.
    if (dockspace_flags & ImGuiDockNodeFlags_PassthruCentralNode)
        window_flags |= ImGuiWindowFlags_NoBackground;

    // Important: note that we proceed even if Begin() returns false (aka window is collapsed).
    // This is because we want to keep our DockSpace() active. If a DockSpace() is inactive,
    // all active windows docked into it will lose their parent and become undocked.
    // We cannot preserve the docking relationship between an active window and an inactive docking, otherwise
    // any change of dockspace/settings would lead to windows being stuck in limbo and never being visible.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("DockSpace Demo", nullptr, window_flags);
    ImGui::PopStyleVar();

    if (opt_fullscreen)
        ImGui::PopStyleVar(2);

    // set dockspace size based on viewport size
    ImGuiIO &io = ImGui::GetIO();
    ImGuiStyle &style = ImGui::GetStyle();
    float minWinSizeX = style.WindowMinSize.x;
    style.WindowMinSize.x = 275.0f;

    // Submit the DockSpace
    if (io.ConfigFlags & ImGuiConfigFlags_DockingEnable)
    {
        ImGuiID dockspace_id = ImGui::GetID("DockSpaceMain");
        ImGui::DockSpace(dockspace_id, ImVec2(0.0f, 0.0f), dockspace_flags);
    };
};

static LRESULT CALLBACK WindowProc(HWND wnd, UINT msg, WPARAM w_param, LPARAM l_param)
{
    // Imgui event handler
    if (ImGui_ImplWin32_WndProcHandler(wnd, msg, w_param, l_param))
    {
        return 1;
    };

    switch (msg)
    {
    case WM_SIZE:
    {
        int width = (int)LOWORD(l_param);
        int height = (int)HIWORD(l_param);

        if (platform_state.width != width || platform_state.height != height)
        {
            if (renderer_state.rtView)
            {
                // release old swap chain buffers
                renderer_state.context->ClearState();
                renderer_state.rtView->Release();
                renderer_state.rtView = NULL;
            };

            HRESULT hr = renderer_state.swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
            if (FAILED(hr))
            {
                MessageBoxA(NULL, "Failed to resize swap chain!", "Error", MB_OK | MB_ICONERROR);
                ExitProcess(1);
            };

            // create RenderTarget view for new backbuffer texture
            ID3D11Texture2D *backbuffer;
            renderer_state.swapChain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&backbuffer);
            renderer_state.device->CreateRenderTargetView((ID3D11Resource *)backbuffer, NULL, &renderer_state.rtView);
            backbuffer->Release();

            platform_state.width = width;
            platform_state.height = height;

            if (platform_state.on_event)
            {
                Event evnt{};
                evnt.type = EventType::WINDOW_RESIZE_EVENT;
                evnt.data.window_resize_event.width = platform_state.width;
                evnt.data.window_resize_event.height = platform_state.height;
                platform_state.on_event(&evnt);
            };
        };
        return 0;
    };
    break;
    case WM_DESTROY:
    {
        PostQuitMessage(0);
        return 0;
    };
    }
    return DefWindowProcA(wnd, msg, w_param, l_param);
};

static void platform_process_messages()
{
    // process all incoming Windows messages
    MSG msg{};
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
    {
        switch (msg.message)
        {
        case WM_QUIT:
        {
            platform_state.running = false;
        }
        break;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP:
        {
            // NOTE: Right alt behaves like altGr (left ctrl + right alt) on Non-US layout keyboards
            WORD vk_code = LOWORD(msg.wParam);   // virtual key
            WORD key_flags = HIWORD(msg.lParam); // Includes repeat count, scan code, extended key and other flags
            WORD scan_code = LOBYTE(key_flags);  // scan code
            // right side keys have the extended bit set.
            BOOL is_extended_key = (key_flags & KF_EXTENDED) == KF_EXTENDED; // extended-key flag, 1 if scancode has 0xE0 prefix
            if (is_extended_key)
            {
                scan_code = MAKEWORD(scan_code, 0xE0); // if extended-key flag set then join the extended flag with the scan code.
            };

            int pressed = (msg.lParam & (1 << 31)) == 0 ? 1 : 0;

            switch (vk_code)
            {
            case VK_SHIFT:   // converts to VK_LSHIFT or VK_RSHIFT
            case VK_CONTROL: // converts to VK_LCONTROL or VK_RCONTROL
            case VK_MENU:    // converts to VK_LMENU or VK_RMENU
                vk_code = LOWORD(MapVirtualKeyA(scan_code, MAPVK_VSC_TO_VK_EX));
                break;
            };

            bool changed = platform_input_state.keys[vk_code] != pressed;
            if (changed)
            {
                platform_input_state.keys[vk_code] = pressed;
            };

            if (platform_state.on_event)
            {
                Event evnt{};
                evnt.type = pressed ? EventType::KEY_PRESSED_EVENT : EventType::KEY_RELEASED_EVENT;
                evnt.data.key_press_event.key_code = (unsigned int)vk_code;
                evnt.data.key_press_event.key_repeat = changed ? 0 : 1;
                platform_state.on_event(&evnt);
            };
        }
        break;
        case WM_LBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_MBUTTONUP:
        case WM_RBUTTONUP:
        {
            int button = MouseCode::Last; // invalid/max button.
            int pressed = msg.message == WM_LBUTTONDOWN || msg.message == WM_RBUTTONDOWN || msg.message == WM_MBUTTONDOWN;

            switch (msg.message)
            {
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            {
                button = MouseCode::Left;
            }
            break;
            case WM_MBUTTONDOWN:
            case WM_MBUTTONUP:
            {
                button = MouseCode::Middle;
            }
            break;
            case WM_RBUTTONDOWN:
            case WM_RBUTTONUP:
            {
                button = MouseCode::Right;
            }
            break;
            };

            bool changed = platform_input_state.mouse_btn[button] != pressed;
            if (changed)
            {
                platform_input_state.mouse_btn[button] = pressed;
            };

            if (platform_state.on_event)
            {
                Event evnt{};
                evnt.type = pressed ? EventType::MOUSE_BTN_PRESSED_EVENT : EventType::MOUSE_BTN_RELEASED_EVENT;
                evnt.data.mouse_btn_press_event.mouse_code = (unsigned int)button;
                platform_state.on_event(&evnt);
            };
        }
        break;
        case WM_MOUSEWHEEL:
        {
            if (platform_state.on_event)
            {
                float z_delta = GET_WHEEL_DELTA_WPARAM(msg.wParam) / (float)WHEEL_DELTA;

                Event evnt{};
                evnt.type = EventType::MOUSE_SCROLL_EVENT;
                evnt.data.mouse_scroll_event.y_offset = z_delta;
                platform_state.on_event(&evnt);
            };
        }
        break;
        case WM_MOUSEMOVE:
        {
            float x_pos = (float)GET_X_LPARAM(msg.lParam);
            float y_pos = (float)GET_Y_LPARAM(msg.lParam);

            if (platform_input_state.mouse_pos.x != x_pos || platform_input_state.mouse_pos.y != y_pos)
            {
                platform_input_state.prev_mouse_pos.x = platform_input_state.mouse_pos.x;
                platform_input_state.prev_mouse_pos.y = platform_input_state.mouse_pos.y;
                platform_input_state.mouse_pos.x = x_pos;
                platform_input_state.mouse_pos.y = y_pos;
            };

            if (platform_state.on_event)
            {
                Event evnt{};
                evnt.type = EventType::MOUSE_MOVED_EVENT;
                evnt.data.mouse_move_event.x_pos = platform_input_state.mouse_pos.x;
                evnt.data.mouse_move_event.y_pos = platform_input_state.mouse_pos.y;
                evnt.data.mouse_move_event.prev_x_pos = platform_input_state.prev_mouse_pos.x;
                evnt.data.mouse_move_event.prev_y_pos = platform_input_state.prev_mouse_pos.y;
                platform_state.on_event(&evnt);
            };
        }
        break;
        default:
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
        continue;
    };
};

void platform_init(PlatformInit *platform_init_data)
{
    platform_state.width = platform_init_data->width;
    platform_state.height = platform_init_data->height;
    platform_state.title = platform_init_data->title;
    platform_state.on_init = platform_init_data->on_init;
    platform_state.on_render = platform_init_data->on_render;
    platform_state.on_event = platform_init_data->on_event;
    platform_state.on_cleanup = platform_init_data->on_cleanup;

    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr))
    {
        MessageBoxA(0, "Failed to intialize COM!", "Error", MB_OK | MB_ICONERROR);
        ExitProcess(1);
    };

    // register window class to have custom WindowProc callback
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "ui_template_window_class";

    ATOM atom = RegisterClassExA(&wc);
    if (atom == NULL)
    {
        MessageBoxA(0, "Failed to register window class!", "Error", MB_OK | MB_ICONERROR);
        ExitProcess(1);
    };

    platform_state.instance_h = wc.hInstance;
    platform_state.window_class_name = wc.lpszClassName;

    DWORD exstyle = WS_EX_APPWINDOW | WS_EX_NOREDIRECTIONBITMAP;

    // Create Window
    // =============
    platform_state.window_h = CreateWindowExA(exstyle, wc.lpszClassName, platform_state.title,
                                              WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 
                                              platform_state.width, platform_state.height, NULL, NULL, wc.hInstance, NULL);

    if (platform_state.window_h == NULL)
    {
        MessageBoxA(0, "Failed to create window!", "Error", MB_OK | MB_ICONERROR);
        ExitProcess(1);
    };

    // D3D11 Init (Renderer)
    // =====================
    d3d11_init();

    // Setup ImGui
    // ===========
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = "config/imgui.ini";

    (void)io;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Enable Keyboard Controls
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;  // Enable Gamepad Controls
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;     // Enable Docking
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;   // Enable Multi-Viewport / Platform Windows

    ImGui::StyleColorsDark();

    // When viewports are enabled we tweak WindowRounding/WindowBg so platform windows can look identical to regular ones.
    ImGuiStyle &imgui_style = ImGui::GetStyle();
    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
    {
        imgui_style.WindowRounding = 0.0f;
        imgui_style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    };

    // Setup Platform/Renderer backends
    ImGui_ImplWin32_Init(platform_state.window_h);
    ImGui_ImplDX11_Init(renderer_state.device, renderer_state.context);

    // Init application interface
    if (platform_state.on_init)
        platform_state.on_init();

    // show the window
    ShowWindow(platform_state.window_h, SW_SHOWDEFAULT);
};

void platform_run()
{
    platform_state.running = true;
    while (platform_state.running)
    {
        platform_process_messages();

        FLOAT color[] = {0.1f, 0.1f, 0.1f, 1.f};
        renderer_state.context->ClearRenderTargetView(renderer_state.rtView, color);
        renderer_state.context->OMSetRenderTargets(1, &renderer_state.rtView, NULL);

        // Start ImGui frame
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        imgui_dockspace_init();

        if (platform_state.on_render)
            platform_state.on_render();

        ImGui::End(); // end dockspace

        ImGui::Render();
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        // Update and Render additional Platform Windows
        ImGuiIO &io = ImGui::GetIO();
        if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
        {
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
        }

        renderer_state.swapChain->Present(platform_state.vsync, 0);
    };

    if (platform_state.on_cleanup)
        platform_state.on_cleanup();

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    d3d11_cleanup();

    DestroyWindow(platform_state.window_h);
    UnregisterClassA(platform_state.window_class_name, platform_state.instance_h);

    CoUninitialize();
};