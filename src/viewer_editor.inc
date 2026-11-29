    void start_pen(POINT point) {
        if(!image||loading||floating||cropping)return;
        const auto style=editor_chrome.pen();cancel_pointer();SetFocus(hwnd);
        pen_player=player;player.playing=false;KillTimer(hwnd,2);
        renderer.pen_style=style;renderer.pen_points={floating_point(point)};SetCapture(hwnd);update();
    }
    void finish_pen(POINT point) {
        auto points=renderer.pen_points;if(points.size()<65536)points.push_back(floating_point(point));else points.back()=floating_point(point);const auto style=renderer.pen_style;
        cancel_pointer();const auto region=selection;
        edit([&](const Image &source){return draw_pen(source,points,style,region,edit_memory());},false);
    }
    void start_text(POINT point) {
        if(!image||loading||floating||cropping)return;
        auto stamp=std::make_shared<Image>(editor_chrome.text_image(edit_memory()));
        auto canvas=std::make_shared<Image>(still_frame(*image,player.frame,false));
        const auto p=floating_point(point);FloatingPaste next{image,canvas,stamp,{},player,view,{},slideshow,false};
        next.previous_selection=selection;next.text_annotation=true;
        next.box={p.x+stamp->width/2.,p.y+stamp->height/2.,double(stamp->width),double(stamp->height),0};
        cancel_pointer();floating=std::move(next);selection={};player.playing=false;KillTimer(hwnd,2);toolbar.floating(true);
        refresh_menu();layout();update();
    }
    void refresh_text() {
        if(!floating||!floating->text_annotation)return;
        auto stamp=std::make_shared<Image>(editor_chrome.text_image(edit_memory()));auto box=floating->box;
        const auto corner=box.point(-box.width/2,-box.height/2);
        box.width=stamp->width*(box.width/floating->source->width);box.height=stamp->height*(box.height/floating->source->height);
        const auto after=box.point(-box.width/2,-box.height/2);box.cx+=corner.x-after.x;box.cy+=corner.y-after.y;
        if(!box.valid())throw std::invalid_argument("文字のサイズが大きすぎます。");floating->source=std::move(stamp);floating->box=box;update();
    }
    void begin_crop() {
        if(!image||loading)return;
        if(editor_mode)choose_tool(SelectionTool::Crop);
        else {cancel_pointer();if(floating)cancel_floating();if(cropping)cancel_crop();}
        const Rect bounds=selection.empty()?Rect{0,0,int(image->width),int(image->height)}:Rect{selection.x,selection.y,selection.w,selection.h};
        CropPreview next{image,{bounds.x+bounds.w/2.,bounds.y+bounds.h/2.,double(bounds.w),double(bounds.h),0},selection,player,1};
        cropping=std::move(next);selection={};player.playing=false;KillTimer(hwnd,2);layout();
        SendMessageW(editor_chrome.control(editor_id::CropDecimal),BM_SETCHECK,BST_UNCHECKED,0);
        editor_chrome.crop_zoom(settings.crop_precision_zoom);update();
    }
    void keep_moved_crop_edges_visible(const FloatingBox &before, const FloatingBox &after) {
        const ViewportTransform viewport(view);
        const auto handles = before.handles();
        auto low = viewport.to_client(handles.front());
        auto high = low;
        for (const auto handle : handles) {
            const auto p = viewport.to_client(handle);
            low.x = std::min(low.x, p.x);
            low.y = std::min(low.y, p.y);
            high.x = std::max(high.x, p.x);
            high.y = std::max(high.y, p.y);
        }
        // After a translation, keep the leading handle within reach. At high
        // zoom an edge may already be off screen; leave that axis alone.
        const auto offset = [](double first, double last, double delta, double size) {
            const double edge = delta < 0 ? first : last;
            if (delta == 0 || edge < -0.5 || edge > size + 0.5)
                return 0.0;
            const double moved = edge + delta;
            const double inset = std::min(4.0, size / 2);
            if (delta > 0 && moved >= size - 0.5)
                return size - inset - moved;
            if (delta < 0 && moved < 0.5)
                return inset - moved;
            return 0.0;
        };
        const double dx = offset(low.x, high.x, (after.cx - before.cx) * view.scale, view.width);
        const double dy = offset(low.y, high.y, (after.cy - before.cy) * view.scale, view.height);
        if (dx || dy) {
            view.free_pan = true;
            view.pan_x += dx;
            view.pan_y += dy;
        }
    }
    void cancel_crop() {
        if(!cropping)return;
        // A typed zoom value may still have focus when Enter or Esc ends crop.
        try{settings.crop_precision_zoom=static_cast<int>(std::lround(editor_chrome.crop_zoom()));}catch(const std::exception &){}
        auto old=std::move(*cropping);cropping.reset();crop_drag.reset();renderer.crop_box.reset();
        if(image==old.origin){selection=std::move(old.selection);player=std::move(old.player);reset_animation_clock();}
        cancel_pointer();if(slideshow)SetTimer(hwnd,2,settings.interval,nullptr);layout();update();
    }
    void commit_crop() {
        if(!cropping)return;if(image!=cropping->origin){cancel_crop();return;}
        apply_editor_bounds();if(!begin_edit())return;
        feedback_begin(CommitSelection,L"トリミングを処理中…");
        auto frame=still_frame(*image,player.frame,false);frame.metadata=current_metadata();
        if(image->animated()||image->format==L"見開き")frame.path.clear();
        auto result=std::make_shared<Image>(crop_oriented(frame,cropping->box,cropping->scale,edit_memory()));
        cancel_crop();replace(std::move(result));
    }
    void apply_editor_bounds() {
        if(cropping){const auto box=editor_chrome.edited_bounds(cropping->box);const auto scale=editor_chrome.output_scale();cropping->box=box;cropping->scale=scale;}
        else if(floating&&!floating->text_annotation)floating->box=editor_chrome.edited_bounds(floating->box);
        update();
    }
    // Move one side of the oriented box in its own coordinates; the opposite
    // side stays fixed even when the box is rotated.
    void crop_adjust_edge(int edge,double amount) {
        using namespace editor_id;
        if(!cropping||!std::isfinite(amount))return;
        auto &box=cropping->box;
        const bool horizontal=edge==CropLeft||edge==CropRight;
        const double old_size=horizontal?box.width:box.height;
        const double size=std::clamp(old_size-amount,1.,65535.);
        const double moved=old_size-size;
        const double dx=edge==CropLeft?moved/2:edge==CropRight?-moved/2:0;
        const double dy=edge==CropTop?moved/2:edge==CropBottom?-moved/2:0;
        const auto center=box.point(dx,dy);
        auto next=box;next.cx=center.x;next.cy=center.y;
        if(horizontal)next.width=size;else next.height=size;
        if(next.valid())box=next;
        update();
    }
    double crop_edge_amount(int edge) const {
        using namespace editor_id;
        const auto &box=cropping->box;
        switch(edge){
        case CropLeft:return box.cx-box.width/2;
        case CropRight:return cropping->origin->width-box.cx-box.width/2;
        case CropTop:return box.cy-box.height/2;
        case CropBottom:return cropping->origin->height-box.cy-box.height/2;
        default:return 0;
        }
    }
    void crop_zoom_point(FloatPoint target,double percent) {
        // Resolve scrollbar visibility at the new zoom before centering the
        // selected point so the point stays centered in the usable viewport.
        view.manual=true;view.free_pan=true;view.scale=std::clamp(percent/100.,.00001,50.);
        sync_canvas_scrollbars();
        view.pan_x=view.width/2-target.x*view.scale-view.base_x();
        view.pan_y=view.height/2-target.y*view.scale-view.base_y();
        update();
    }
    void crop_zoom_button(int index) {
        if(!cropping)return;
        if(index==4){cropping->precision_zoom_active=false;view.apply_fit(Fit::Contain);update();return;}
        const auto &box=cropping->box;
        const auto target=box.point((index%3-1)*box.width/2,(index/3-1)*box.height/2);
        cropping->precision_zoom_active=true;
        crop_zoom_point(target,editor_chrome.crop_zoom());
    }
    void crop_zoom_changed() {
        if(!cropping)return;
        const auto percent=editor_chrome.crop_zoom();
        settings.crop_precision_zoom=static_cast<int>(std::lround(percent));
        if(cropping->precision_zoom_active){
            const FloatPoint center{(view.width/2-view.left())/view.scale,(view.height/2-view.top())/view.scale};
            crop_zoom_point(center,percent);
        }
    }
    // A wheel event can target one field while a different field retains an
    // unfinished edit. Apply only the notified value; do not parse or discard
    // the text that still has focus.
    void apply_crop_field(int id) {
        using namespace editor_id;
        if(!cropping)return;
        auto box=cropping->box;
        if(id==X){const auto x=editor_chrome.number(X,-1e7,1e7);if(x!=editor_chrome.crop_value(box.cx-box.width/2))box.cx=x+box.width/2;}
        else if(id==Y){const auto y=editor_chrome.number(Y,-1e7,1e7);if(y!=editor_chrome.crop_value(box.cy-box.height/2))box.cy=y+box.height/2;}
        else if(id==Scale){cropping->scale=editor_chrome.output_scale();update();return;}
        else {
            const double width=id==W?editor_chrome.number(W,1,65535):box.width;
            const double height=id==H?editor_chrome.number(H,1,65535):box.height;
            const double angle=id==Angle?editor_chrome.number(Angle,-360000,360000):box.angle;
            const auto anchor=int(SendMessageW(editor_chrome.control(Anchor),CB_GETCURSEL,0,0));
            box=resize_box_at_anchor(box,width,height,angle,anchor);
        }

        if(!box.valid())throw std::invalid_argument("Invalid edit bounds");
        cropping->box=box;update();
    }
    void export_drag() {
        if(!image||loading||floating||cropping)return;
        const auto source=image;
        const auto path=prepared_export_path(true);
        const auto was_playing=player.playing;cancel_pointer();player.playing=false;update();
        try{dialogs.file_drag(path);}catch(...){if(image==source)player.playing=was_playing;update();throw;}
        if(image==source)player.playing=was_playing;update();
    }
    void copy_temporary_export_path() {
        if(!image||loading||floating||cropping)return;
        feedback_begin(editor_id::TempPath,L"画像を一時保存中…");
        try {
            const auto metadata=current_metadata();
            const auto path=export_drag_path(*image,player.frame,editor_chrome.text(editor_id::Name),
                                             editor_chrome.export_format(),document_save_options(),&metadata);
            copy_clipboard_text(hwnd,path.wstring());
        } catch (...) {
            feedback_cancel();
            throw;
        }
        feedback_done(editor_id::TempPath,L"一時保存パスをコピーしました");
    }
    void editor_notification(int id,int code) {
        using namespace editor_id;
        // Editing native text fields must keep their keyboard focus and IME.
        if(cropping){
            try{
                if(id==CropDecimal&&code==BN_CLICKED){
                    if(!editor_chrome.crop_decimal()){
                        auto &b=cropping->box;
                        b=resize_box_at_anchor(b,std::round(b.width),std::round(b.height),std::round(b.angle),editor_chrome.crop_anchor());
                        b.cx=std::round(b.cx-b.width/2)+b.width/2;b.cy=std::round(b.cy-b.height/2)+b.height/2;
                        cropping->scale=std::round(cropping->scale*100)/100;
                    }
                    update();return;
                }
                if(id>=CropZoom0&&id<=CropZoom8&&code==BN_CLICKED){
                    const int index=id-CropZoom0;
                    if(index!=4)crop_zoom_changed();
                    crop_zoom_button(index);editor_chrome.error(L"");return;
                }
                if(id==CropZoom&&(code==EN_KILLFOCUS||code==CropWheelChange)){crop_zoom_changed();editor_chrome.error(L"");return;}
                int edge=0,delta=0;
                switch(id){
                case CropTopMinus:edge=CropTop;delta=-1;break;case CropTopPlus:edge=CropTop;delta=1;break;
                case CropLeftMinus:edge=CropLeft;delta=-1;break;case CropLeftPlus:edge=CropLeft;delta=1;break;
                case CropRightMinus:edge=CropRight;delta=-1;break;case CropRightPlus:edge=CropRight;delta=1;break;
                case CropBottomMinus:edge=CropBottom;delta=-1;break;case CropBottomPlus:edge=CropBottom;delta=1;break;
                default:break;
                }
                if(edge&&code==BN_CLICKED){crop_adjust_edge(edge,delta*(editor_chrome.crop_decimal()?0.1:1.));editor_chrome.error(L"");return;}
                if((id==CropTop||id==CropLeft||id==CropRight||id==CropBottom)&&(code==EN_KILLFOCUS||code==CropWheelChange)){
                    if(std::abs(std::remainder(cropping->box.angle,360.))<1e-8)
                        {
                            const double current=crop_edge_amount(id), entered=editor_chrome.crop_edge(id);
                            if(std::abs(entered-editor_chrome.crop_value(current))>1e-7)crop_adjust_edge(id,entered-current);
                        }
                    editor_chrome.error(L"");return;
                }
            }catch(const std::exception &e){editor_chrome.error(widen(e.what()));return;}
        }
        if(id==Apply){FeedbackCommand feedback(*this,CommitSelection,false);if(cropping)commit_crop();else if(floating){if(floating->text_annotation)refresh_text();else apply_editor_bounds();commit_floating();}SetFocus(hwnd);return;}
        if(id==Cancel){command(CancelSelection);SetFocus(hwnd);return;}
        if(id==Drag){export_drag();return;}
        if(id==TempPath&&code==BN_CLICKED){copy_temporary_export_path();SetFocus(hwnd);return;}
        if(id==Format && code==CBN_SELCHANGE && paste_export) {
            paste_export->format = editor_chrome.export_format();
            return;
        }
        if(id==Details){editor_chrome.notification(id,code);layout();update();return;}
        if(editor_chrome.notification(id,code)){refresh_text();return;}
        if(id==TextUpdate){try{refresh_text();editor_chrome.error(L"");}catch(const std::exception &e){editor_chrome.error(widen(e.what()));}return;}
        if((cropping||(floating&&!floating->text_annotation))&&id>=X&&id<=Scale&&(code==EN_KILLFOCUS||code==CropWheelChange)){
            try{if(cropping&&code==CropWheelChange)apply_crop_field(id);else apply_editor_bounds();editor_chrome.error(L"");}catch(const std::exception &e){editor_chrome.error(widen(e.what()));}return;}
        if(((id==TextSize||(id>=OutlineWidth&&id<=ShadowOpacity))&&code==EN_KILLFOCUS)||(id==Font&&(code==CBN_SELCHANGE||code==CBN_KILLFOCUS)))
            try{refresh_text();editor_chrome.error(L"");}catch(const std::exception &e){editor_chrome.error(widen(e.what()));}
    }
