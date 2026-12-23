#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/async.hpp>
#include <string>
#include <cctype>

using namespace geode::prelude;

namespace {
constexpr auto API = "https://gdplus-race-api.onrender.com";
enum class WatchRequest { None, Session, Feed, CreatePost, Like, Save, Comment, Follow, Report, Search, Trending, Following, UploadUrl, UploadBinary, CreateUploadedPost };

std::string escapeJson(std::string const& value) {
    std::string out;
    for (char c : value) {
        if (c == '\\' || c == '"') out += '\\';
        if (c == '\n' || c == '\r') continue;
        out += c;
    }
    return out;
}

class WatchPopup : public Popup {
    async::TaskHolder<web::WebResponse> m_listener;
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_feed = nullptr;
    CCTextInputNode* m_title = nullptr;
    CCTextInputNode* m_url = nullptr;
    CCTextInputNode* m_comment = nullptr;
    std::string m_token;
    std::string m_firstPost;
    std::string m_firstCreator;
    WatchRequest m_request = WatchRequest::None;
    bool m_pending = false;
    std::string m_uploadTitle;
    std::string m_uploadUrl;
    std::string m_uploadObjectKey;
    std::string m_uploadContentType;
    ByteVector m_uploadBytes;

    void status(std::string const& value) {
        if (m_status) m_status->setString(value.c_str());
    }
    void send(std::string const& method, std::string const& path, WatchRequest kind, std::string const& body = {}) {
        if (m_pending) return;
        m_pending = true;
        m_request = kind;
        web::WebRequest request;
        request.header("Accept", "application/json");
        if (!m_token.empty()) request.header("Authorization", "Bearer " + m_token);
        if (method == "GET") m_listener.spawn(request.get(std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        else {
            request.header("Content-Type", "application/json");
            if (!body.empty()) request.bodyString(body);
            m_listener.spawn(request.send(method, std::string(API) + path), [this](web::WebResponse response) { onTask(std::move(response)); });
        }
        status("Connecting to GD+ Watch...");
    }
    void connect() {
        if (!m_token.empty()) { loadFeed(); return; }
        send("POST", "/v1/session", WatchRequest::Session, R"({"displayName":"GD+ Player"})");
    }
    void loadFeed() { send("GET", "/v1/watch/feed", WatchRequest::Feed); }

    void onRefresh(CCObject*) { loadFeed(); }
    void onSearch(CCObject*) {
        auto query=m_title?std::string(m_title->getString()):"";
        if(query.size()<2){status("Enter at least 2 characters in the title field to search.");return;}
        std::string encoded;
        for(char c:query){
            if(c==' ')encoded+="%20";
            else if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_')encoded+=c;
            else{status("Search supports letters, numbers, spaces, - and _.");return;}
        }
        send("GET","/v1/watch/feed?q="+encoded,WatchRequest::Search);
    }
    void onTrending(CCObject*) { send("GET","/v1/watch/feed?sort=trending",WatchRequest::Trending); }
    void onFollowing(CCObject*) { send("GET","/v1/watch/feed?sort=following",WatchRequest::Following); }

    void onPickVideo(CCObject*) {
        if (m_pending) { status("Wait for the current request to finish."); return; }
        file::FilePickOptions options;
        options.filters.push_back({"Supported videos", {"*.mp4", "*.webm", "*.mov"}});
        status("Choose an MP4, WebM, or MOV video (max 100 MB).");
        Ref<WatchPopup> self(this);
        async::spawn(file::pick(file::PickMode::OpenFile, std::move(options)),
            [self](Result<std::optional<asp::fs::Path>> result) {
                if (!result) { self->status("Could not open the video picker."); return; }
                auto selected = result.unwrap();
                if (!selected) { self->status("Video selection cancelled."); return; }
                auto path = selected.value();
                auto name = path.string();
                auto ext = name.substr(name.find_last_of('.') == std::string::npos ? name.size() : name.find_last_of('.') + 1);
                for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                self->m_uploadContentType = ext == "mp4" ? "video/mp4" : ext == "webm" ? "video/webm" : ext == "mov" ? "video/quicktime" : "";
                if (self->m_uploadContentType.empty()) { self->status("Choose an MP4, WebM, or MOV video."); return; }
                auto title = self->m_title ? std::string(self->m_title->getString()) : "";
                if (title.size() < 2) { self->status("Enter a video title before choosing a file."); return; }
                auto bytes = file::readBinary(path);
                if (!bytes) { self->status("Could not read the selected video."); return; }
                self->m_uploadBytes = std::move(bytes).unwrap();
                if (self->m_uploadBytes.empty() || self->m_uploadBytes.size() > 100 * 1024 * 1024) {
                    self->m_uploadBytes.clear();
                    self->status("Video must be between 1 byte and 100 MB.");
                    return;
                }
                self->m_uploadTitle = title;
                auto body = fmt::format(R"({{"contentType":"{}","size":{}}})", self->m_uploadContentType, self->m_uploadBytes.size());
                self->send("POST", "/v1/watch/upload-url", WatchRequest::UploadUrl, body);
            });
    }
    void onPost(CCObject*) {
        auto title = m_title ? std::string(m_title->getString()) : "";
        auto url = m_url ? std::string(m_url->getString()) : "";
        if (title.size() < 2 || url.rfind("https://", 0) != 0) {
            status("Add a title and an HTTPS video URL.");
            return;
        }
        auto body = fmt::format(R"({{"title":"{}","mediaUrl":"{}","mediaType":"video"}})",
            escapeJson(title), escapeJson(url));
        send("POST", "/v1/watch/posts", WatchRequest::CreatePost, body);
    }
    void onLike(CCObject*) {
        if (m_firstPost.empty()) { status("Refresh the feed first."); return; }
        send("POST", "/v1/watch/posts/" + m_firstPost + "/like", WatchRequest::Like, "{}");
    }
    void onSave(CCObject*) {
        if (m_firstPost.empty()) { status("Refresh the feed first."); return; }
        send("POST", "/v1/watch/posts/" + m_firstPost + "/save", WatchRequest::Save, "{}");
    }
    void onFollow(CCObject*) {
        if(m_firstCreator.empty()){status("Refresh the feed first.");return;}
        send("POST","/v1/creators/"+m_firstCreator+"/follow",WatchRequest::Follow,"{}");
    }
    void onReport(CCObject*) {
        if(m_firstPost.empty()){status("Refresh the feed first.");return;}
        send("POST","/v1/watch/posts/"+m_firstPost+"/report",WatchRequest::Report,R"({"reason":"Content review requested"})");
    }
    void onComment(CCObject*) {
        auto body = m_comment ? std::string(m_comment->getString()) : "";
        if (m_firstPost.empty() || body.empty()) { status("Refresh the feed and enter a comment."); return; }
        send("POST", "/v1/watch/posts/" + m_firstPost + "/comments", WatchRequest::Comment,
            fmt::format(R"({{"body":"{}"}})", escapeJson(body)));
    }
    void onTask(web::WebResponse response) {
        m_pending = false;
        if (!response.ok()) {
            status(fmt::format("Watch service error ({})", response.code()));
            return;
        }
        if (m_request == WatchRequest::UploadBinary) {
            auto body = fmt::format(R"({{"title":"{}","objectKey":"{}","mediaType":"video"}})",
                escapeJson(m_uploadTitle), escapeJson(m_uploadObjectKey));
            send("POST", "/v1/watch/posts", WatchRequest::CreateUploadedPost, body);
            return;
        }
        auto parsed = response.json();
        if (!parsed) { status("Couldn't read Watch response."); return; }
        auto data = parsed.unwrap();
        switch (m_request) {
            case WatchRequest::Session: {
                auto token = data["token"].asString();
                if (!token) { status("Could not create GD+ session."); return; }
                m_token = token.unwrap();
                Mod::get()->setSavedValue("gdplus-race-token", m_token);
                loadFeed();
                return;
            }
            case WatchRequest::Feed:
            case WatchRequest::Search:
            case WatchRequest::Trending:
            case WatchRequest::Following: {
                auto posts = data["posts"].asArray();
                m_firstPost.clear();
                m_firstCreator.clear();
                std::string output = m_request==WatchRequest::Trending ? "GD+ WATCH — TRENDING\n\n" : m_request==WatchRequest::Following ? "GD+ WATCH — FOLLOWING\n\n" : m_request==WatchRequest::Search ? "GD+ WATCH — SEARCH RESULTS\n\n" : "GD+ WATCH — LATEST VIDEOS\n\n";
                if (posts) for (auto const& post : posts.unwrap()) {
                    auto id = post["id"].asString();
                    auto creatorId = post["creator_id"].asString();
                    auto title = post["title"].asString();
                    auto creator = post["creator_name"].asString();
                    auto likes = post["likes"].asInt();
                    auto comments = post["comments"].asInt();
                    auto url = post["media_url"].asString();
                    if (m_firstPost.empty() && id) m_firstPost = id.unwrap();
                    if (m_firstCreator.empty() && creatorId) m_firstCreator = creatorId.unwrap();
                    output += fmt::format("{}\nby {}  |  {} likes  |  {} comments\n",
                        title ? title.unwrap() : "Untitled",
                        creator ? creator.unwrap() : "Creator",
                        likes ? likes.unwrap() : 0, comments ? comments.unwrap() : 0);
                    if (url) output += url.unwrap().substr(0, 75) + "\n";
                    output += "\n";
                }
                if (!posts || posts.unwrap().empty()) output += "No videos yet. Post a public HTTPS video link to get started.\n";
                if (m_feed) m_feed->setString(output.c_str());
                status(fmt::format("{} video(s) loaded. Like/Save/Comment uses the first post.", posts ? posts.unwrap().size() : 0));
                return;
            }
            case WatchRequest::UploadUrl: {
                auto uploadUrl = data["uploadUrl"].asString();
                auto objectKey = data["objectKey"].asString();
                if (!uploadUrl || !objectKey) { status("Storage did not return an upload destination."); return; }
                m_uploadUrl = uploadUrl.unwrap();
                m_uploadObjectKey = objectKey.unwrap();
                m_pending = true;
                m_request = WatchRequest::UploadBinary;
                web::WebRequest upload;
                upload.header("Content-Type", m_uploadContentType);
                upload.body(std::move(m_uploadBytes));
                m_listener.spawn(upload.put(m_uploadUrl), [this](web::WebResponse response) { onTask(std::move(response)); });
                status("Uploading video...");
                return;
            }
            case WatchRequest::CreateUploadedPost:
                status("Video uploaded and posted to GD+ Watch.");
                m_uploadUrl.clear(); m_uploadObjectKey.clear(); m_uploadTitle.clear(); m_uploadBytes.clear();
                loadFeed(); return;
            case WatchRequest::CreatePost: status("Video link posted."); loadFeed(); return;
            case WatchRequest::Like: status("Liked the top video."); loadFeed(); return;
            case WatchRequest::Save: status("Saved the top video."); loadFeed(); return;
            case WatchRequest::Comment: status("Comment posted."); loadFeed(); return;
            case WatchRequest::Follow: status("Following creator."); loadFeed(); return;
            case WatchRequest::Report: status("Report submitted for review."); loadFeed(); return;
            default: return;
        }
    }
    bool init() override {
        if (!Popup::init(420.f, 390.f)) return false;
#if defined(GDPLUS_IOS_UI)
        this->setScale(0.82f);
#endif
        setTitle("GD+ WATCH");
        m_token = Mod::get()->getSavedValue<std::string>("gdplus-race-token", "");
        m_status = CCLabelBMFont::create("Loading Watch...", "chatFont.fnt");
        m_status->setScale(.38f);
        m_mainLayer->addChildAtPosition(m_status, Anchor::Top, {0.f, -30.f});
        m_feed = CCLabelBMFont::create("Loading videos...", "chatFont.fnt");
        m_feed->setScale(.34f);
        m_feed->setAnchorPoint({0.f, 1.f});
        m_feed->setAlignment(kCCTextAlignmentLeft);
        m_feed->setWidth(365.f);
        m_mainLayer->addChildAtPosition(m_feed, Anchor::Center, {-178.f, 34.f});
        m_title = CCTextInputNode::create(155.f, 22.f, "Video title", "bigFont.fnt");
        m_url = CCTextInputNode::create(230.f, 22.f, "HTTPS video URL", "bigFont.fnt");
        m_comment = CCTextInputNode::create(230.f, 22.f, "Comment", "bigFont.fnt");
        m_mainLayer->addChildAtPosition(m_title, Anchor::Bottom, {-112.f, 88.f});
        m_mainLayer->addChildAtPosition(m_url, Anchor::Bottom, {95.f, 88.f});
        m_mainLayer->addChildAtPosition(m_comment, Anchor::Bottom, {0.f, 55.f});
        auto add = [this](char const* label, auto handler, float x, float y) {
            auto item = CCMenuItemSpriteExtra::create(
                ButtonSprite::create(label, "goldFont.fnt", "GJ_button_01.png", .52f),
                this, handler);
            m_buttonMenu->addChildAtPosition(item, Anchor::Bottom, {x, y});
        };
        add("Refresh", menu_selector(WatchPopup::onRefresh), -140.f, 20.f);
        add("Post URL", menu_selector(WatchPopup::onPost), -45.f, 20.f);
        add("Upload File", menu_selector(WatchPopup::onPickVideo), -145.f, -12.f);
        add("Like Top", menu_selector(WatchPopup::onLike), 55.f, 20.f);
        add("Save Top", menu_selector(WatchPopup::onSave), 145.f, 20.f);
        add("Comment", menu_selector(WatchPopup::onComment), 0.f, -12.f);
        add("Follow Creator", menu_selector(WatchPopup::onFollow), -85.f, -42.f);
        add("Report", menu_selector(WatchPopup::onReport), 85.f, -42.f);
        add("Search", menu_selector(WatchPopup::onSearch), -125.f, -72.f);
        add("Trending", menu_selector(WatchPopup::onTrending), 0.f, -72.f);
        add("Following", menu_selector(WatchPopup::onFollowing), 125.f, -72.f);
        connect();
        return true;
    }
public:
    static WatchPopup* create() {
        auto ret = new WatchPopup();
        if (ret && ret->init()) { ret->autorelease(); return ret; }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};
}

void showGDPlusWatchPopup() {
    if (auto popup = WatchPopup::create()) popup->show();
}
