// Independent experimental UWP XAML launcher. No game or Jadyx source included.
// The shell can choose only folders inside its own ApplicationData directory;
// the conventional UWP FolderPicker is unsupported on Xbox.
// Build/test status: unverified on WindowsStore and Xbox.
#include <windows.h>
#include <windows.applicationmodel.activation.h>
#include <windows.storage.h>
#include <windows.storage.accesscache.h>
#include <windows.ui.xaml.h>
#include <windows.ui.xaml.controls.h>
#include <windows.ui.xaml.media.h>
#include <ppltasks.h>
#include <collection.h>  // C++/CX begin/end for range-for over IVectorView
#include <string>
#include <vector>
#include "uwp/files/file_action_gate.h"

using namespace Platform;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::Storage;
using namespace Windows::Storage::AccessCache;
using namespace Windows::Foundation::Collections;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace concurrency;

extern int wos_d3d12_execution_smoke();

namespace WosUwp {
const wchar_t* kGameFolderToken = L"spideruwp.game-folder.v1";
const wchar_t* kDefaultDirectory = L"WebOfShadows";

ref class LauncherApp sealed : Application {
internal:
    LauncherApp() {}

protected:
    virtual void OnLaunched(LaunchActivatedEventArgs^) override {
        root_ = ApplicationData::Current->LocalFolder;

        auto screen = ref new StackPanel();
        screen->Margin = Thickness(32, 24, 32, 24);

        auto title = Label(L"SPIDER UWP", 36);
        screen->Children->Append(title);
        screen->Children->Append(Label(L"Web of Shadows (Xbox 360) — experimental", 18));

        selected_ = Label(L"Pasta do jogo: nao selecionada", 16);
        screen->Children->Append(selected_);

        play_ = ButtonFor(L"Iniciar jogo", ref new RoutedEventHandler(
            this, &LauncherApp::OnPlay));
        play_->IsEnabled = false; // Never pretend a real game runtime is available.
        screen->Children->Append(play_);
        screen->Children->Append(Label(
            L"Inicializacao desabilitada ate a integracao real do runtime PPC/ReXGlue.", 14));

        folder_button_ = ButtonFor(L"Criar / abrir pasta do jogo", ref new RoutedEventHandler(
            this, &LauncherApp::OnCreateFolder));
        screen->Children->Append(folder_button_);
        screen->Children->Append(ButtonFor(L"Gerenciador de arquivos", ref new RoutedEventHandler(
            this, &LauncherApp::OnFiles)));
        screen->Children->Append(ButtonFor(L"Voltar uma pasta", ref new RoutedEventHandler(
            this, &LauncherApp::OnBack)));
        name_input_ = ref new TextBox();
        name_input_->Header = L"Nome de subpasta ou novo nome";
        name_input_->PlaceholderText = L"Nome (sem barras)";
        screen->Children->Append(name_input_);
        screen->Children->Append(ButtonFor(L"Criar subpasta", ref new RoutedEventHandler(
            this, &LauncherApp::OnNewFolder)));
        screen->Children->Append(ButtonFor(L"Colar arquivo na pasta atual", ref new RoutedEventHandler(
            this, &LauncherApp::OnPaste)));
        screen->Children->Append(ButtonFor(L"Usar pasta atual para o jogo", ref new RoutedEventHandler(
            this, &LauncherApp::OnSelectCurrent)));
        screen->Children->Append(ButtonFor(L"Voltar a raiz do aplicativo", ref new RoutedEventHandler(
            this, &LauncherApp::OnFiles)));

        screen->Children->Append(Label(
            L"Transferencia pela rede: planejada (portal LAN com pareamento); ainda indisponivel.", 14));

        gpu_ = ButtonFor(L"Testar D3D12 / memoria GPU", ref new RoutedEventHandler(
            this, &LauncherApp::OnGpuProbe));
        screen->Children->Append(gpu_);

        location_ = Label(L"Arquivos: carregando...", 15);
        screen->Children->Append(location_);
        listing_ = ref new StackPanel();
        screen->Children->Append(listing_);

        status_ = Label(L"Nenhum jogo incluido no aplicativo.", 15);
        screen->Children->Append(status_);

        auto scroll = ref new ScrollViewer();
        scroll->Content = screen;
        Window::Current->Content = scroll;
        Window::Current->Activate();
        folder_button_->Focus(FocusState::Programmatic);

        Navigate(root_);
        auto access = StorageApplicationPermissions::FutureAccessList;
        if (access->ContainsItem(ref new String(kGameFolderToken))) {
            create_task(access->GetFolderAsync(ref new String(kGameFolderToken))).then(
                [this](task<StorageFolder^> task) {
                    try {
                        auto folder = task.get();
                        if (folder) {
                            selected_folder_ = folder;
                            selected_->Text = (ref new String(L"Pasta do jogo: ")) + folder->Path;
                        }
                    } catch (Exception^) {
                        // A stale/removed folder must not be mistaken for a valid game install.
                        StorageApplicationPermissions::FutureAccessList->Remove(
                            ref new String(kGameFolderToken));
                        selected_->Text = L"Pasta anterior nao esta mais disponivel.";
                    }
                }, task_continuation_context::use_current());
        }
    }

private:
    StorageFolder^ root_;
    StorageFolder^ current_;
    StorageFolder^ selected_folder_;
    StackPanel^ listing_;
    TextBlock^ selected_;
    TextBlock^ location_;
    TextBlock^ status_;
    Button^ play_;
    Button^ gpu_;
    Button^ folder_button_;
    TextBox^ name_input_;
    std::vector<StorageFolder^> history_;
    StorageFile^ clipboard_;
    bool move_clipboard_ = false;

    static TextBlock^ Label(String^ value, double size) {
        auto label = ref new TextBlock();
        label->Text = value;
        label->FontSize = size;
        label->TextWrapping = TextWrapping::Wrap;
        label->Margin = Thickness(0, 4, 0, 8);
        return label;
    }

    static Button^ ButtonFor(String^ value, RoutedEventHandler^ handler) {
        auto button = ref new Button();
        button->Content = value;
        button->Margin = Thickness(0, 4, 0, 4);
        button->Click += handler;
        return button;
    }

    void Navigate(StorageFolder^ folder) {
        if (!folder) return;
        if (current_ && current_ != folder) history_.push_back(current_);
        current_ = folder;
        listing_->Children->Clear();
        location_->Text = (ref new String(L"Gerenciador: ")) + folder->Path;
        create_task(folder->GetFoldersAsync()).then(
            [this, folder](task<IVectorView<StorageFolder^>^> pending) {
                try {
                    auto folders = pending.get();
                    if (folder != current_) return; // Ignore stale asynchronous result.
                    for (auto item : folders) {
                        auto button = ButtonFor((ref new String(L"[Pasta] ")) + item->Name,
                            ref new RoutedEventHandler([this, item](Object^, RoutedEventArgs^) {
                                Navigate(item);
                            }));
                        auto row = ref new StackPanel();
                        row->Orientation = Orientation::Horizontal;
                        row->Children->Append(button);
                        row->Children->Append(ButtonFor(L"Renomear", ref new RoutedEventHandler(
                            [this, item](Object^, RoutedEventArgs^) { Rename(item); })));
                        row->Children->Append(ButtonFor(L"Excluir", ref new RoutedEventHandler(
                            [this, item](Object^, RoutedEventArgs^) { Delete(item); })));
                        listing_->Children->Append(row);
                    }
                } catch (Exception^) {
                    if (folder == current_)
                        status_->Text = L"Falha ao enumerar pastas autorizadas.";
                }
            }, task_continuation_context::use_current());

        create_task(folder->GetFilesAsync()).then(
            [this, folder](task<IVectorView<StorageFile^>^> pending) {
                try {
                    auto files = pending.get();
                    if (folder != current_) return;
                    for (auto item : files) {
                        auto row = ref new StackPanel();
                        row->Orientation = Orientation::Horizontal;
                        row->Children->Append(Label((ref new String(L"[Arquivo] ")) + item->Name, 15));
                        row->Children->Append(ButtonFor(L"Copiar", ref new RoutedEventHandler(
                            [this, item](Object^, RoutedEventArgs^) {
                                clipboard_ = item;
                                move_clipboard_ = false;
                                status_->Text = L"Arquivo escolhido para copiar. Abra o destino e escolha Colar.";
                            })));
                        row->Children->Append(ButtonFor(L"Mover", ref new RoutedEventHandler(
                            [this, item](Object^, RoutedEventArgs^) {
                                clipboard_ = item;
                                move_clipboard_ = true;
                                status_->Text = L"Arquivo escolhido para mover. Abra o destino e escolha Colar.";
                            })));
                        row->Children->Append(ButtonFor(L"Renomear", ref new RoutedEventHandler(
                            [this, item](Object^, RoutedEventArgs^) { Rename(item); })));
                        row->Children->Append(ButtonFor(L"Excluir", ref new RoutedEventHandler(
                            [this, item](Object^, RoutedEventArgs^) { Delete(item); })));
                        listing_->Children->Append(row);
                    }
                } catch (Exception^) {
                    if (folder == current_)
                        status_->Text = L"Falha ao enumerar arquivos autorizados.";
                }
            }, task_continuation_context::use_current());
    }

    // Input is one direct child name, never an absolute or client-supplied path.
    static bool SafeLeaf(String^ value) {
        if (!value || !value->Length()) return false;
        const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            value->Data(), static_cast<int>(value->Length()), nullptr, 0, nullptr, nullptr);
        if (size <= 0) return false;
        std::string utf8(static_cast<size_t>(size), '\0');
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            value->Data(), static_cast<int>(value->Length()), &utf8[0], size,
            nullptr, nullptr) != size) return false;
        return utf8.find('/') == std::string::npos && files_ui::safe_relative(utf8);
    }

    void Rename(IStorageItem^ item) {
        auto requested = name_input_->Text;
        if (!SafeLeaf(requested)) {
            status_->Text = L"Nome invalido; digite um nome sem barras.";
            return;
        }
        auto confirm = ref new ContentDialog();
        confirm->Title = L"Renomear item?";
        confirm->Content = (ref new String(L"Renomear: ")) + item->Name;
        confirm->PrimaryButtonText = L"Renomear";
        confirm->SecondaryButtonText = L"Cancelar";
        create_task(confirm->ShowAsync()).then(
            [this, item, requested](task<ContentDialogResult> pending) {
                try {
                    if (pending.get() != ContentDialogResult::Primary) return;
                    create_task(item->RenameAsync(requested, NameCollisionOption::FailIfExists)).then(
                        [this](task<void> done) {
                            try { done.get(); status_->Text = L"Item renomeado."; Navigate(current_); }
                            catch (Exception^) { status_->Text = L"Falha ao renomear."; }
                        }, task_continuation_context::use_current());
                } catch (Exception^) { status_->Text = L"Renomeacao cancelada."; }
            }, task_continuation_context::use_current());
    }

    void Delete(IStorageItem^ item) {
        auto confirm = ref new ContentDialog();
        confirm->Title = L"Confirmar exclusao permanente";
        confirm->Content = (ref new String(L"Excluir: ")) + item->Name;
        confirm->PrimaryButtonText = L"Excluir";
        confirm->SecondaryButtonText = L"Cancelar";
        create_task(confirm->ShowAsync()).then(
            [this, item](task<ContentDialogResult> pending) {
                try {
                    if (pending.get() != ContentDialogResult::Primary) return;
                    create_task(item->DeleteAsync(StorageDeleteOption::PermanentDelete)).then(
                        [this](task<void> done) {
                            try { done.get(); status_->Text = L"Item excluido."; Navigate(current_); }
                            catch (Exception^) { status_->Text = L"Falha ao excluir."; }
                        }, task_continuation_context::use_current());
                } catch (Exception^) { status_->Text = L"Exclusao cancelada."; }
            }, task_continuation_context::use_current());
    }

    void OnPaste(Object^, RoutedEventArgs^) {
        auto file = clipboard_;
        auto destination = current_;
        if (!file || !destination) {
            status_->Text = L"Escolha primeiro um arquivo para copiar ou mover.";
            return;
        }
        if (!move_clipboard_) {
            status_->Text = L"Copiando arquivo no armazenamento privado...";
            create_task(file->CopyAsync(destination, file->Name,
                NameCollisionOption::FailIfExists)).then(
                [this](task<StorageFile^> pending) {
                    try { pending.get(); status_->Text = L"Arquivo copiado."; Navigate(current_); }
                    catch (Exception^) { status_->Text = L"Falha ao copiar (destino existente ou sem espaco)."; }
                }, task_continuation_context::use_current());
            return;
        }
        auto confirm = ref new ContentDialog();
        confirm->Title = L"Mover arquivo?";
        confirm->Content = (ref new String(L"O original sera removido da pasta de origem: ")) + file->Name;
        confirm->PrimaryButtonText = L"Mover";
        confirm->SecondaryButtonText = L"Cancelar";
        create_task(confirm->ShowAsync()).then(
            [this, file, destination](task<ContentDialogResult> pending) {
                try {
                    if (pending.get() != ContentDialogResult::Primary) return;
                    create_task(file->MoveAsync(destination, file->Name,
                        NameCollisionOption::FailIfExists)).then(
                        [this, file](task<void> done) {
                            try {
                                done.get();
                                if (clipboard_ == file) clipboard_ = nullptr;
                                status_->Text = L"Arquivo movido.";
                                Navigate(current_);
                            } catch (Exception^) { status_->Text = L"Falha ao mover arquivo."; }
                        }, task_continuation_context::use_current());
                } catch (Exception^) { status_->Text = L"Movimentacao cancelada."; }
            }, task_continuation_context::use_current());
    }

    void OnNewFolder(Object^, RoutedEventArgs^) {
        const auto requested = name_input_->Text;
        if (!SafeLeaf(requested)) {
            status_->Text = L"Nome de subpasta invalido.";
            return;
        }
        create_task(current_->CreateFolderAsync(requested, CreationCollisionOption::FailIfExists)).then(
            [this](task<StorageFolder^> done) {
                try { done.get(); status_->Text = L"Subpasta criada."; Navigate(current_); }
                catch (Exception^) { status_->Text = L"Falha ao criar subpasta."; }
            }, task_continuation_context::use_current());
    }

    void OnBack(Object^, RoutedEventArgs^) {
        if (history_.empty()) {
            Navigate(root_);
            return;
        }
        auto previous = history_.back();
        history_.pop_back();
        current_ = previous;
        Navigate(previous);
    }

    void OnCreateFolder(Object^, RoutedEventArgs^) {
        status_->Text = L"Criando ou abrindo pasta privada...";
        create_task(root_->CreateFolderAsync(
            ref new String(kDefaultDirectory), CreationCollisionOption::OpenIfExists)).then(
            [this](task<StorageFolder^> pending) {
                try {
                    auto folder = pending.get();
                    Navigate(folder);
                    status_->Text = L"Pasta pronta. Selecione 'Usar pasta atual'.";
                } catch (Exception^) {
                    status_->Text = L"Nao foi possivel criar a pasta.";
                }
            }, task_continuation_context::use_current());
    }

    void OnFiles(Object^, RoutedEventArgs^) {
        history_.clear();
        current_ = root_;
        Navigate(root_);
    }

    void OnSelectCurrent(Object^, RoutedEventArgs^) {
        if (!current_) return;
        try {
            StorageApplicationPermissions::FutureAccessList->AddOrReplace(
                ref new String(kGameFolderToken), current_);
            selected_folder_ = current_;
            selected_->Text = (ref new String(L"Pasta do jogo: ")) + current_->Path;
            status_->Text = L"Local salvo. O jogo ainda nao pode ser iniciado.";
        } catch (Exception^) {
            status_->Text = L"Falha ao salvar a permissao da pasta.";
        }
    }

    void OnPlay(Object^, RoutedEventArgs^) {
        // Disabled: do not treat diagnostic code as a game boot.
        status_->Text = L"Runtime real do jogo ainda nao integrado.";
    }

    void OnGpuProbe(Object^, RoutedEventArgs^) {
        gpu_->IsEnabled = false;
        status_->Text = L"Executando diagnostico D3D12 (sem o jogo)...";
        create_task([]() { return wos_d3d12_execution_smoke(); }).then(
            [this](task<int> pending) {
                try {
                    const int code = pending.get();
                    status_->Text = code == 0
                        ? L"Diagnostico D3D12 OK (nao comprova jogo)."
                        : L"Diagnostico D3D12 falhou. Verifique OutputDebugString.";
                } catch (Exception^) {
                    status_->Text = L"Erro no diagnostico D3D12.";
                }
                gpu_->IsEnabled = true;
            }, task_continuation_context::use_current());
    }
};
}

[Platform::MTAThread]
int main(Platform::Array<Platform::String^>^) {
    Application::Start(ref new ApplicationInitializationCallback(
        [](ApplicationInitializationCallbackParams^) {
            ref new WosUwp::LauncherApp();
        }));
    return 0;
}
