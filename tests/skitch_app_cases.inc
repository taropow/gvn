
    void crop_main_toolbar_starts_visual_bounds_and_preserves_cancel_apply_undo() {
        ShowWindow(app.hwnd,SW_SHOWNOACTIVATE);app.settings.confirm_unsaved=false;
        CHECK(SendMessageW(app.toolbar.hwnd,TB_COMMANDTOINDEX,ToolCrop,0)>=0);
        CHECK(!SendMessageW(app.toolbar.hwnd,TB_ISBUTTONENABLED,ToolCrop,0));
        app.replace(selection_fixture(320,200),false,true);const auto original=app.image;
        app.set_edit_mode(false);CHECK(!app.editor_mode&&!app.cropping);
        CHECK(SendMessageW(app.toolbar.hwnd,TB_ISBUTTONENABLED,ToolCrop,0));
        for(int width:{800,400,220}){
            SetWindowPos(app.hwnd,nullptr,0,0,width,520,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);app.layout();
            CHECK(!SendMessageW(app.toolbar.hwnd,TB_ISBUTTONHIDDEN,ToolCrop,0));
        }
        SetWindowPos(app.hwnd,nullptr,0,0,800,600,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        SendMessageW(app.hwnd,WM_COMMAND,MAKEWPARAM(ToolCrop,0),reinterpret_cast<LPARAM>(app.toolbar.hwnd));
        CHECK(!app.editor_mode&&app.left==0&&!IsWindowVisible(app.editor_tools.bar_window()));
        CHECK(app.cropping&&app.cropping->box.width==320);
        CHECK(SUCCEEDED(app.render_scene())&&app.renderer.crop_box);
        CHECK(SendMessageW(app.toolbar.hwnd,TB_ISBUTTONCHECKED,ToolCrop,0));
        CHECK(app.image==original&&!app.modified&&!app.undo_image);
        const auto center=app.cropping->box;
        selection_mouse(WM_LBUTTONDOWN,80,60,MK_LBUTTON);selection_mouse(WM_MOUSEMOVE,90,68,MK_LBUTTON);selection_mouse(WM_LBUTTONUP,90,68);
        CHECK(app.cropping->box.cx>center.cx&&app.cropping->box.cy>center.cy&&!app.editor_mode);
        const auto before=app.cropping->box;const auto corner=before.point(before.width/2,before.height/2);
        const auto visible_corner=selection_screen(int(corner.x),int(corner.y));
        CHECK(visible_corner.x>=app.left&&visible_corner.x<app.left+app.view.width);
        CHECK(visible_corner.y>=app.top&&visible_corner.y<app.top+app.view.height);
        selection_mouse(WM_LBUTTONDOWN,corner.x,corner.y,MK_LBUTTON);selection_mouse(WM_MOUSEMOVE,corner.x-20,corner.y-15,MK_LBUTTON);selection_mouse(WM_LBUTTONUP,corner.x-20,corner.y-15);
        CHECK(app.cropping->box.width<before.width&&app.cropping->box.height<before.height&&app.image==original&&!app.modified);
        SendMessageW(app.editor_chrome.control(editor_id::Cancel),BM_CLICK,0,0);
        CHECK(!app.cropping&&app.image==original&&!app.modified);
        CHECK(!SendMessageW(app.toolbar.hwnd,TB_ISBUTTONCHECKED,ToolCrop,0));
        app.selection={20,30,120,90};
        SendMessageW(app.hwnd,WM_COMMAND,MAKEWPARAM(ToolCrop,0),reinterpret_cast<LPARAM>(app.toolbar.hwnd));
        CHECK(app.cropping&&app.cropping->box.width==120&&app.cropping->box.height==90);
        SendMessageW(app.editor_chrome.control(editor_id::Apply),BM_CLICK,0,0);
        CHECK(!app.cropping&&app.image->width==120&&app.image->height==90&&app.modified&&app.undo_image==original);
        CHECK(app.image->frames[0].pixels[0]==original->frames[0].pixels[30*320+20]);
        command(Undo);CHECK(app.image==original&&!app.modified);
        CHECK(!app.editor_mode&&app.left==0&&!IsWindowVisible(app.editor_tools.bar_window()));
        app.set_edit_mode(true);command(ToolCrop);CHECK(app.editor_mode&&app.left>0&&app.cropping);command(CancelSelection);CHECK(app.editor_mode);
        app.set_edit_mode(false);command(CloseImage);CHECK(!SendMessageW(app.toolbar.hwnd,TB_ISBUTTONENABLED,ToolCrop,0));
        CHECK(notices.empty());
    }
    bool skitch_visible(HWND child){if(!child)return false;for(;;){if(!(GetWindowLongPtrW(child,GWL_STYLE)&WS_VISIBLE))return false;if(child==app.hwnd)return true;child=GetParent(child);if(!child)return false;}}
    void timestamp_export_name_on_open_new_and_every_successful_paste_keeps_manual_edits() {
        const SYSTEMTIME known{2026,10,5,23,0,4,9,0};CHECK(EditorChrome::timestamp_name(known)==L"image20261023_000409");
        app.settings.confirm_unsaved=false;open(fixture(L"display-alpha.png"));
        auto field=app.editor_chrome.control(editor_id::Name);CHECK(field);
        const auto valid=[&]{const auto name=app.editor_chrome.text(editor_id::Name);CHECK(name.size()==20&&name.starts_with(L"image")&&name[13]==L'_');
            for(size_t n=5;n<name.size();++n)if(n!=13)CHECK(name[n]>=L'0'&&name[n]<=L'9');
            SYSTEMTIME now{};GetLocalTime(&now);CHECK(name.substr(0,13)==EditorChrome::timestamp_name(now).substr(0,13));};
        valid();SetWindowTextW(field,L"custom-name");command(ZoomIn);command(Negative);CHECK(app.editor_chrome.text(editor_id::Name)==L"custom-name");
        command(Undo);CHECK(app.editor_chrome.text(editor_id::Name)==L"custom-name");open(fixture(L"display-alpha.png"));valid();
        const auto pasted=load_image(fixture(L"alpha.png"));copy_image(app.hwnd,pasted,0);command(NewPaste);valid();
        SetWindowTextW(field,L"clipboard-first");command(NewPaste);valid();CHECK(app.image->frames[0].pixels==pasted.frames[0].pixels);
        SetWindowTextW(field,L"existing-canvas");app.settings.paste_mode=PasteIntoCanvas;command(Paste);valid();
        CHECK(app.image->path.empty());SetWindowTextW(field,L"keep-on-edit");command(FitImage);command(ToolPen);command(ToggleEditor);CHECK(app.editor_chrome.text(editor_id::Name)==L"keep-on-edit");
    }
    void skitch_pen_text_native_controls_alpha_apply_cancel_undo() {
        ShowWindow(app.hwnd,SW_SHOWNOACTIVATE);app.settings.confirm_unsaved=false;
        app.replace(new_image(320,200),false,true);const auto original=app.image;
        command(ToolPen);command(Actual);CHECK(app.editor_mode&&app.selection_tool==App::SelectionTool::Pen);
        CHECK(skitch_visible(app.editor_chrome.control(editor_id::Width)));
        SetWindowTextW(app.editor_chrome.control(editor_id::Width),L"8");
        size_t allocations{};app.editing.allocating=[&](size_t){++allocations;};
        selection_mouse(WM_LBUTTONDOWN,30,40,MK_LBUTTON);selection_mouse(WM_MOUSEMOVE,100,80,MK_LBUTTON);CHECK(allocations==0);
        CHECK(app.pen_player&&app.image==original&&!app.modified&&app.renderer.pen_points.size()==2);
        selection_mouse(WM_LBUTTONUP,110,80);CHECK(allocations>0&&!app.pen_player&&app.modified&&app.undo_image==original);app.editing.allocating={};
        CHECK(app.image->frames[0].pixels[40*320+30].a>0&&app.image->frames[0].pixels[0].a==0);
        command(Undo);CHECK(app.image==original&&!app.modified);
        selection_mouse(WM_LBUTTONDOWN,35,40,MK_LBUTTON);selection_mouse(WM_MOUSEMOVE,90,50,MK_LBUTTON);
        SendMessageW(app.hwnd,WM_CANCELMODE,0,0);CHECK(!app.pen_player&&app.image==original&&app.renderer.pen_points.empty());
        command(ToolText);command(Actual);auto input=app.editor_chrome.control(editor_id::Text);
        SetWindowTextW(input,L"日本語 ABC\n文字");SetWindowTextW(app.editor_chrome.control(editor_id::TextSize),L"24");
        MSG key{};key.hwnd=input;key.message=WM_KEYDOWN;key.wParam=VK_SPACE;CHECK(!app.route_key(key));
        selection_mouse(WM_LBUTTONDOWN,40,50,MK_LBUTTON);CHECK(app.floating&&app.floating->text_annotation&&app.image==original&&!app.modified);
        CHECK(skitch_visible(app.editor_chrome.control(editor_id::Apply))&&skitch_visible(app.editor_chrome.control(editor_id::Cancel)));
        const auto stamp=app.floating->source;CHECK(stamp->height>30);size_t alpha{};for(auto p:stamp->frames[0].pixels)alpha+=p.a>0;CHECK(alpha>50);
        SendMessageW(app.editor_chrome.control(editor_id::Cancel),BM_CLICK,0,0);CHECK(!app.floating&&app.image==original&&!app.modified);
        selection_mouse(WM_LBUTTONDOWN,40,50,MK_LBUTTON);SetWindowTextW(input,L"即時適用した文字");SendMessageW(app.editor_chrome.control(editor_id::Apply),BM_CLICK,0,0);
        CHECK(!app.floating&&app.modified&&app.undo_image==original);CHECK(app.image->frames[0].pixels[0].a==0);
        command(Undo);CHECK(app.image==original&&!app.modified);
    }
    void skitch_crop_handles_numeric_bounds_buttons_cancel_apply_undo() {
        ShowWindow(app.hwnd,SW_SHOWNOACTIVATE);app.settings.confirm_unsaved=false;
        auto source=new_image(320,200);for(int y=0;y<200;++y)for(int x=0;x<320;++x)source.frames[0].pixels[size_t(y)*320+x]={uint8_t(x),uint8_t(y),50,uint8_t((x+y)%255+1)};
        app.replace(std::move(source),false,true);const auto original=app.image;command(ToolCrop);command(Actual);
        CHECK(app.cropping&&app.image==original&&!app.modified&&app.cropping->box.width==320);
        auto width_control=app.editor_chrome.control(editor_id::W);SetWindowTextW(width_control,L"0");
        MSG invalid{};invalid.hwnd=width_control;invalid.message=WM_KEYDOWN;invalid.wParam=VK_RETURN;
        CHECK(app.route_key(invalid)&&app.cropping&&app.cropping->box.width==320&&!app.modified);
        CHECK(!app.editor_chrome.text(editor_id::Error).empty());SetWindowTextW(width_control,L"320");
        for(auto [id,value]:{std::pair{editor_id::X,L"20"},{editor_id::Y,L"30"},{editor_id::W,L"120"},{editor_id::H,L"90"}})SetWindowTextW(app.editor_chrome.control(id),value);
        SendMessageW(app.editor_chrome.top,WM_COMMAND,MAKEWPARAM(editor_id::W,EN_KILLFOCUS),reinterpret_cast<LPARAM>(app.editor_chrome.control(editor_id::W)));
        CHECK(app.cropping->box.width==120&&app.cropping->box.height==90&&app.cropping->box.cx==80&&app.cropping->box.cy==75);
        selection_mouse(WM_LBUTTONDOWN,60,60,MK_LBUTTON);selection_mouse(WM_MOUSEMOVE,70,68,MK_LBUTTON);selection_mouse(WM_LBUTTONUP,70,68);
        CHECK(app.cropping->box.cx==90&&app.cropping->box.cy==83&&app.image==original&&!app.modified);
        CHECK(SUCCEEDED(app.render_scene())&&app.renderer.crop_box);
        SendMessageW(app.editor_chrome.control(editor_id::Cancel),BM_CLICK,0,0);CHECK(!app.cropping&&app.image==original&&!app.modified);
        app.selection={20,30,120,90};command(ToolCrop);command(Actual);SendMessageW(app.editor_chrome.control(editor_id::Apply),BM_CLICK,0,0);
        CHECK(!app.cropping&&app.image->width==120&&app.image->height==90&&app.modified&&app.undo_image==original);
        CHECK(app.image->frames[0].pixels[0]==original->frames[0].pixels[30*320+20]);
        command(Undo);CHECK(app.image==original&&!app.modified);
        app.selection={40,50,80,60};command(SelectMove);CHECK(app.floating);
        CHECK(skitch_visible(app.editor_chrome.control(editor_id::Apply))&&skitch_visible(app.editor_chrome.control(editor_id::Cancel)));
        CHECK(SendMessageW(app.toolbar.hwnd,TB_COMMANDTOINDEX,CommitSelection,0)<0);
        SendMessageW(app.editor_chrome.control(editor_id::Cancel),BM_CLICK,0,0);CHECK(!app.floating&&app.image==original);
    }
    void skitch_bottom_export_moves_status_icon_names_formats_and_ole_payload() {
        ShowWindow(app.hwnd,SW_SHOWNOACTIVATE);app.settings.confirm_unsaved=false;
        auto source=new_image(40,30);source.frames[0].pixels[0]={240,20,90,128};source.frames[0].pixels[1]={15,90,200,255};
        app.replace(std::move(source),false,true);const auto original=app.image;
        CHECK(SendMessageW(app.status,SB_GETICON,0,0)<=0&&skitch_visible(app.editor_chrome.bottom));
        auto drag=app.editor_chrome.control(editor_id::Drag);SetWindowTextW(app.editor_chrome.control(editor_id::Name),L"テスト画像");
        for(int logical:{960,520,360,120})for(UINT dpi:{96u,144u,192u}){
            const int width=MulDiv(logical,dpi,96);app.editor_chrome.layout_status(app.hwnd,app.status,{0,0,width,MulDiv(26,dpi,96)},dpi,true,true);
            CHECK(GetParent(app.editor_chrome.bottom)==app.status);
            RECT previous{},panel{};GetClientRect(app.editor_chrome.bottom,&panel);
            for(int id:{editor_id::Drag,editor_id::TempPath,editor_id::Name,editor_id::Format}){RECT r{};GetWindowRect(app.editor_chrome.control(id),&r);MapWindowPoints(nullptr,app.editor_chrome.bottom,reinterpret_cast<POINT *>(&r),2);
                CHECK(r.left>=previous.right&&r.top>=0&&r.right<=width&&r.bottom<=panel.bottom);CHECK(std::abs((r.top+r.bottom)-(previous.top+previous.bottom))<=MulDiv(4,dpi,96)||id==editor_id::Drag);previous=r;}}
        app.layout();
        std::vector<std::filesystem::path> exported;
        app.dialogs.file_drag=[&](const auto &path){CHECK(GetCapture()!=drag&&!app.player.playing&&std::filesystem::is_regular_file(path));
            FORMATETC format{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};const auto data=file_data_object(path);CHECK(data->QueryGetData(&format)==S_OK);
            const auto decoded=load_image(path);CHECK(decoded.width==40&&decoded.height==30);
            if(path.extension()==L".png")CHECK(decoded.frames[0].pixels==original->frames[0].pixels);exported.push_back(path);};
        const auto send=[&](UINT msg,int x,int y,WPARAM flags=MK_LBUTTON){SendMessageW(drag,msg,flags,MAKELPARAM(x,y));};
        SetFocus(app.hwnd);send(WM_LBUTTONDOWN,10,10);CHECK(app.editor_chrome.dragging());send(WM_MOUSEMOVE,11,10);send(WM_LBUTTONUP,11,10,0);CHECK(exported.empty());
        for(int n=0;n<4;++n){SendMessageW(app.editor_chrome.control(editor_id::Format),CB_SETCURSEL,n,0);
            send(WM_LBUTTONDOWN,10,10);CHECK(GetCapture()==drag);send(WM_MOUSEMOVE,60,30);CHECK(GetCapture()!=drag&&exported.size()==size_t(n+1));}
        CHECK(exported[0].filename()==L"テスト画像.png"&&exported[1].extension()==L".jpg"&&exported[2].extension()==L".bmp"&&exported[3].extension()==L".gif");
        for(const auto &p:exported)std::filesystem::remove_all(p.parent_path());
        CHECK(app.image==original&&!app.modified);command(ToolCrop);CHECK(!IsWindowEnabled(drag));command(CancelSelection);CHECK(IsWindowEnabled(drag));
    }
    void status_temp_export_copies_current_image_path_and_preserves_document() {
        ShowWindow(app.hwnd,SW_SHOWNOACTIVATE);app.settings.confirm_unsaved=false;
        CHECK(!skitch_visible(app.editor_chrome.bottom));
        const auto original=copy(L"alpha.png",L"source.png");
        const auto original_bytes=read_file(original);
        open(original);command(FlipH);
        const auto edited=app.image;const auto undo=app.undo_image;
        CHECK(app.modified);
        const auto button=app.editor_chrome.control(editor_id::TempPath);
        CHECK(button&&skitch_visible(button)&&IsWindowEnabled(button));
        SetWindowTextW(app.editor_chrome.control(editor_id::Name),L"共有 テスト");
        app.settings.saving.png.transparency=PngTransparency::Opaque;
        const auto click=[&]{SendMessageW(button,BM_CLICK,0,0);return std::filesystem::path(file_name_clipboard_value());};
        const auto first=click();
        CHECK(first.is_absolute()&&first.filename()==L"共有 テスト.png"&&first!=original);
        CHECK(std::filesystem::equivalent(first.parent_path().parent_path(),std::filesystem::temp_directory_path()/L"GVN"/L"drag"));
        CHECK(load_image(first).frames[0].pixels==edited->frames[0].pixels);
        const auto second=click();
        CHECK(first!=second&&std::filesystem::exists(first)&&std::filesystem::exists(second));
        CHECK(app.image==edited&&app.undo_image==undo&&app.modified&&read_file(original)==original_bytes);
        command(ToolCrop);CHECK(!IsWindowEnabled(button));
        CHECK(click()==second);command(CancelSelection);CHECK(IsWindowEnabled(button));
        auto animated=load_image(fixture(L"blend.apng"));CHECK(animated.animated());
        app.replace(std::move(animated),false,true);app.player.playing=false;app.player.seek(1);
        SendMessageW(app.editor_chrome.control(editor_id::Format),CB_SETCURSEL,4,0);
        app.settings.saving.webp.lossless=true;app.settings.saving.webp.preserve_alpha=true;
        const auto webp=click();const auto decoded=load_image(webp);
        CHECK(webp.extension()==L".webp"&&!decoded.animated()&&decoded.frames[0].pixels==app.image->frames[1].pixels);
        for(const auto &p:{first,second,webp}){CHECK(std::filesystem::remove(p));CHECK(std::filesystem::remove(p.parent_path()));}
    }
    void annotation_effect_controls_and_multiple_undo_redo_are_transactional(){
        ShowWindow(app.hwnd,SW_SHOWNOACTIVATE);app.settings.confirm_unsaved=false;app.replace(new_image(320,200),false,true);command(ToolPen);command(Actual);
        auto click=[&](int id){SendMessageW(app.editor_chrome.control(id),BM_CLICK,0,0);};click(editor_id::Outline);click(editor_id::Shadow);
        CHECK(app.editor_chrome.pen().effects.outline&&app.editor_chrome.pen().effects.shadow);
        std::vector<std::shared_ptr<Image>> states{app.image};
        for(int n=0;n<6;++n){selection_mouse(WM_LBUTTONDOWN,30,20+n*25,MK_LBUTTON);selection_mouse(WM_LBUTTONUP,180,20+n*25);states.push_back(app.image);}
        for(int n=5;n>=0;--n){command(Undo);CHECK(app.image==states[n]);}
        for(int n=1;n<=6;++n){command(Redo);CHECK(app.image==states[n]);}CHECK(app.redo_history.empty());
        command(Undo);command(Undo);command(Negative);CHECK(app.redo_history.empty());const auto branch=app.image;command(Redo);CHECK(app.image==branch);
        command(ToolText);SetWindowTextW(app.editor_chrome.control(editor_id::Text),L"縁取りと影");selection_mouse(WM_LBUTTONDOWN,40,40,MK_LBUTTON);
        CHECK(app.floating&&app.floating->text_annotation);const auto initial_width=app.floating->source->width;
        SetWindowTextW(app.editor_chrome.control(editor_id::OutlineWidth),L"5");SendMessageW(app.editor_chrome.top,WM_COMMAND,MAKEWPARAM(editor_id::OutlineWidth,EN_KILLFOCUS),0);
        CHECK(app.floating->source->width>initial_width);click(editor_id::Apply);CHECK(!app.floating);command(Undo);CHECK(app.image==branch);command(Redo);CHECK(app.image!=branch);
        app.clear_undo();for(int n=0;n<45;++n)app.change_resolution(100+n,100+n);CHECK(app.undo_history.size()==31);
        for(int n=0;n<32;++n)command(Undo);CHECK(!app.undo_image&&app.current_metadata().dpi_x==112);command(Redo);CHECK(app.current_metadata().dpi_x==113);
        command(CloseImage);CHECK(!app.undo_image&&app.undo_history.empty()&&app.redo_history.empty());
        app.replace(new_image(1024,1024),false,true);app.editing.physical_bytes=[](){return uint64_t(128*1024*1024);};
        for(int n=0;n<10;++n)command(Negative);CHECK(app.undo_image&&app.undo_history.size()<=3);command(Undo);CHECK(app.image);command(Redo);CHECK(app.image);
        auto settings=app.settings;settings.undo_enabled=false;app.apply_settings(settings);CHECK(!app.undo_image&&app.undo_history.empty()&&app.redo_history.empty());
    }
    void multiple_undo_save_retarget_and_document_boundaries(){
        const auto path=copy(L"alpha.png",L"history/source.png"),target=temporary/L"history/saved.png";
        app.settings.confirm_unsaved=false;app.settings.save_as_retarget=true;open(path);const auto original=app.image->frames[0].pixels;
        command(Negative);const auto first=app.image->frames[0].pixels;command(FlipH);const auto second=app.image->frames[0].pixels;
        app.change_resolution(144,144);paths.push_back(target);command(SaveAs);CHECK(!app.modified&&app.image->path==target);
        command(Undo);CHECK(app.image->frames[0].pixels==second&&app.current_metadata().dpi_x!=144&&app.modified&&app.image->path==target);
        command(Undo);CHECK(app.image->frames[0].pixels==first&&app.image->path==target&&app.modified);
        command(Undo);CHECK(app.image->frames[0].pixels==original&&app.image->path==target&&app.modified&&app.current_metadata().source_format==L"PNG");
        for(int n=0;n<3;++n)command(Redo);CHECK(app.image->frames[0].pixels==second&&app.current_metadata().dpi_x==144&&!app.modified&&app.image->path==target);
        const auto saved=app.image;const auto clipboard=load_image(fixture(L"page1.png"));copy_image(app.hwnd,clipboard,0);command(NewPaste);CHECK(app.requested.empty());
        command(Undo);CHECK(app.image==saved&&app.requested==target);command(Undo);CHECK(app.image->frames[0].pixels==second&&app.modified);
        command(Redo);CHECK(app.image==saved&&!app.modified);command(Redo);CHECK(app.image->frames[0].pixels==clipboard.frames[0].pixels&&app.requested.empty());
    }

    void compact_editor_options_and_embedded_status_export(){
        ShowWindow(app.hwnd,SW_SHOWNOACTIVATE);app.settings.confirm_unsaved=false;
        app.replace(new_image(320,200),false,true);
        SetWindowTextW(app.editor_chrome.control(editor_id::Name),L"保存する画像");
        SendMessageW(app.editor_chrome.control(editor_id::Format),CB_SETCURSEL,1,0);
        const auto relative=[](HWND c,HWND parent){RECT b{};GetWindowRect(c,&b);MapWindowPoints(nullptr,parent,reinterpret_cast<POINT *>(&b),2);return b;};
        for(int width:{1648,960,640,360}){
            SetWindowPos(app.hwnd,nullptr,0,0,width,700,SWP_NOMOVE|SWP_NOZORDER);
            const auto status=relative(app.status,app.hwnd),panel=relative(app.editor_chrome.bottom,app.status);
            RECT client{};GetClientRect(app.status,&client);
            CHECK(GetParent(app.editor_chrome.bottom)==app.status&&panel.left>=0&&panel.right<=client.right&&panel.bottom<=client.bottom);
            CHECK(app.bottom==status.bottom-status.top&&app.play_height==0);
            CHECK(status.bottom-status.top==EditorChrome::status_height(GetDpiForWindow(app.hwnd),true));
            int parts[5]{};CHECK(SendMessageW(app.status,SB_GETPARTS,5,reinterpret_cast<LPARAM>(parts))==5&&parts[4]<=panel.left);
            CHECK(app.editor_chrome.text(editor_id::Name)==L"保存する画像"&&SendMessageW(app.editor_chrome.control(editor_id::Format),CB_GETCURSEL,0,0)==1);
        }
        command(ToggleStatus);CHECK(!skitch_visible(app.editor_chrome.bottom)&&app.bottom==0);
        command(ToggleStatus);CHECK(skitch_visible(app.editor_chrome.bottom)&&app.editor_chrome.text(editor_id::Name)==L"保存する画像");
        for(auto mode:{EditorPanel::Pen,EditorPanel::Text})for(int width:{1648,960,520,360})for(UINT dpi:{96u,144u,192u}){
            const int w=MulDiv(width,dpi,96),h=app.editor_chrome.layout_top(app.hwnd,w,0,dpi,true,mode,mode==EditorPanel::Text);
            std::vector<RECT> boxes;
            for(int id=editor_id::Color;id<editor_id::Last;++id)if(const auto c=app.editor_chrome.control(id);c&&GetParent(c)==app.editor_chrome.top&&(GetWindowLongPtrW(c,GWL_STYLE)&WS_VISIBLE)){
                const auto box=relative(c,app.editor_chrome.top);CHECK(box.left>=0&&box.top>=0&&box.right<=w&&box.bottom<=h);
                for(const auto &previous:boxes){RECT intersection{};CHECK(!IntersectRect(&intersection,&box,&previous));}boxes.push_back(box);
            }
            if(width==1648)CHECK(h<=MulDiv(mode==EditorPanel::Pen?40:80,dpi,96));
        }
        app.layout();command(ToolPen);
        CHECK(!IsWindowEnabled(app.editor_chrome.control(editor_id::OutlineWidth))&&!IsWindowEnabled(app.editor_chrome.control(editor_id::ShadowBlur)));
        SendMessageW(app.editor_chrome.control(editor_id::Outline),BM_CLICK,0,0);SendMessageW(app.editor_chrome.control(editor_id::Shadow),BM_CLICK,0,0);
        CHECK(IsWindowEnabled(app.editor_chrome.control(editor_id::OutlineWidth))&&IsWindowEnabled(app.editor_chrome.control(editor_id::ShadowBlur)));
        command(CloseImage);CHECK(!skitch_visible(app.editor_chrome.bottom)&&SendMessageW(app.status,SB_GETPARTS,0,0)==1);
    }
