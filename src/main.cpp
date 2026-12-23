#include <Geode/Geode.hpp>
#include <Geode/binding/ObjectToolbox.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/MDTextArea.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>

using namespace geode::prelude;

// El chat se conserva mientras el juego siga abierto
static std::vector<std::pair<std::string, std::string>> s_chat;

constexpr auto PROMPT = R"(Eres un decorador experto de niveles de Geometry Dash.
Recibes los objetos del nivel como "id,x,y;". La cuadricula es de 30 unidades, el suelo esta en y=0 y un bloque apoyado en el suelo tiene y=15.
Pon SOLO decoracion a lo largo del gameplay, sin tapar pinchos, orbes ni el camino del jugador.
Responde UNICAMENTE con JSON, sin markdown:
{"mensaje":"frase corta sin tildes","colores":[{"canal":1000,"r":0,"g":0,"b":60}],"objetos":[{"id":18,"x":15,"y":15,"r":0,"e":1,"c":1,"z":-1,"o":0}]}
r=rotacion en grados, e=escala, c=canal de color, z=capa (-3 o -1 detras del jugador, 5 delante), o=orden.
En "colores" puedes cambiar canales (1-10, 1000=fondo, 1001=suelo) o dejarlo vacio.
Usa solo ids de este catalogo (id nombre):
)";

class ChatPopup : public Popup {
protected:
    EditorUI* m_ui = nullptr;
    MDTextArea* m_log = nullptr;
    TextInput* m_input = nullptr;
    std::set<int> m_allowed;
    std::string m_catalog;
    async::TaskHolder<web::WebResponse> m_task;
    bool m_busy = false;

    bool init(EditorUI* ui) {
        if (!Popup::init(400.f, 260.f)) return false;
        m_ui = ui;
        this->setTitle("Decorador IA");

        // El catalogo de decoraciones sale del propio juego: no hay ids inventados
        for (auto const& [id, frame] : ObjectToolbox::sharedState()->m_allKeys) {
            std::string name = std::string(frame);
            if (!name.starts_with("d_") && !name.starts_with("gdh_")) continue;
            m_allowed.insert(id);
            m_catalog += fmt::format("{} {};", id, name.substr(0, name.find("_001")));
        }

        m_log = MDTextArea::create("", CCSize{370.f, 150.f});
        m_mainLayer->addChildAtPosition(m_log, Anchor::Center, {0.f, 8.f});

        m_input = TextInput::create(280.f, "Ej: estilo cueva con cadenas", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::None);
        m_input->setMaxCharCount(300);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Bottom, {-45.f, 28.f});

        auto sendSprite = ButtonSprite::create("Enviar");
        sendSprite->setScale(0.7f);
        auto send = CCMenuItemExt::createSpriteExtra(sendSprite, [this](auto*) { this->send(); });
        m_buttonMenu->addChildAtPosition(send, Anchor::Bottom, {148.f, 28.f});

        auto gearSprite = ButtonSprite::create("Ajustes");
        gearSprite->setScale(0.45f);
        auto gear = CCMenuItemExt::createSpriteExtra(gearSprite, [](auto*) {
            openSettingsPopup(Mod::get());
        });
        m_buttonMenu->addChildAtPosition(gear, Anchor::TopRight, {-36.f, -20.f});

        this->refresh();
        return true;
    }

    void refresh(std::string const& status = "") {
        std::string md = s_chat.empty()
            ? "Dime como quieres decorar. Si seleccionas objetos, solo decoro esa parte.\n\n" : "";
        size_t start = s_chat.size() > 4 ? s_chat.size() - 4 : 0;
        for (size_t i = start; i < s_chat.size(); i++)
            md += fmt::format("**{}:** {}\n\n", s_chat[i].first == "user" ? "Tu" : "IA", s_chat[i].second);
        m_log->setText(md + status);
    }

    // Objetos seleccionados o, si no hay, todo el nivel
    std::string levelInfo() {
        auto selected = m_ui->getSelectedObjects();
        auto source = selected && selected->count() ? selected : m_ui->m_editorLayer->m_objects;
        std::string out;
        int n = 0;
        for (auto obj : CCArrayExt<GameObject*>(source)) {
            if (++n > 800) break;
            out += fmt::format("{},{:.0f},{:.0f};", obj->m_objectID, obj->getPositionX(), obj->getPositionY() - 90.f);
        }
        return out;
    }

    void send() {
        std::string text = m_input->getString();
        if (m_busy || text.empty()) return;
        auto mod = Mod::get();
        auto key = mod->getSettingValue<std::string>("api-key");
        if (key.empty()) {
            openSettingsPopup(mod);
            return;
        }
        s_chat.emplace_back("user", text);

        auto messages = matjson::Value::array();
        messages.push(matjson::makeObject({{"role", "system"}, {"content", std::string(PROMPT) + m_catalog}}));
        size_t start = s_chat.size() > 5 ? s_chat.size() - 5 : 0;
        for (size_t i = start; i < s_chat.size(); i++) {
            auto content = s_chat[i].second;
            if (i + 1 == s_chat.size()) content += "\nObjetos del nivel: " + this->levelInfo();
            messages.push(matjson::makeObject({{"role", s_chat[i].first}, {"content", content}}));
        }

        web::WebRequest req;
        req.header("Authorization", "Bearer " + key);
        req.bodyJSON(matjson::makeObject({
            {"model", mod->getSettingValue<std::string>("model")},
            {"messages", messages}
        }));
        req.timeout(asp::Duration::fromSecs(180));

        m_busy = true;
        this->refresh("Pensando... no cierres esta ventana.");
        m_task.spawn(
            req.post(mod->getSettingValue<std::string>("endpoint")),
            [this](web::WebResponse res) { this->onReply(res); });
    }

    // Quita el mensaje fallido; el texto sigue en la caja para reintentar
    void fail(std::string const& why) {
        s_chat.pop_back();
        this->refresh(why);
    }

    void onReply(web::WebResponse const& res) {
        m_busy = false;
        if (!res.ok()) {
            auto detail = res.string().unwrapOr(std::string(res.errorMessage()));
            return this->fail(fmt::format("Error {}: {}", res.code(), detail.substr(0, 250)));
        }
        auto root = res.json().unwrapOr(matjson::Value());
        std::string content = root["choices"][0]["message"]["content"].asString().unwrapOr("");
        auto a = content.find('{'), b = content.rfind('}');
        if (a == std::string::npos || b == std::string::npos) return this->fail("La IA no devolvio JSON. Intenta otra vez.");
        auto parsed = matjson::parse(content.substr(a, b - a + 1));
        if (parsed.isErr()) return this->fail("La IA devolvio un JSON roto. Pide algo mas corto.");
        auto data = parsed.unwrap();

        auto num = [](matjson::Value& v, char const* k, double def) {
            return v[k].asDouble().unwrapOr(def);
        };
        std::string objects;
        int count = 0;
        for (auto& o : data["objetos"]) {
            int id = static_cast<int>(num(o, "id", 0));
            if (!m_allowed.contains(id) || count >= 1500) continue;
            ++count;
            // 121,1 = sin colision, asi la decoracion no rompe el gameplay
            objects += fmt::format("1,{},2,{},3,{},6,{},32,{},21,{},24,{},25,{},121,1;",
                id, num(o, "x", 0), num(o, "y", 15), num(o, "r", 0),
                std::clamp(num(o, "e", 1), 0.1, 4.0),
                static_cast<int>(num(o, "c", 1004)),
                static_cast<int>(num(o, "z", -1)),
                static_cast<int>(num(o, "o", 0)));
        }
        int t = 0;
        for (auto& col : data["colores"]) {
            objects += fmt::format("1,899,2,0,3,{},7,{},8,{},9,{},10,0,23,{},35,1,36,1;",
                315 + 30 * t++,
                static_cast<int>(num(col, "r", 255)), static_cast<int>(num(col, "g", 255)),
                static_cast<int>(num(col, "b", 255)), static_cast<int>(num(col, "canal", 1)));
        }

        s_chat.emplace_back("assistant", data["mensaje"].asString().unwrapOr("Listo."));
        m_input->setString("");
        if (objects.empty()) return this->refresh();

        m_ui->pasteObjects(objects, true, false);
        m_ui->deselectAll();
        this->refresh(fmt::format("{} decoraciones puestas. Cierra para verlas (Deshacer las quita).", count));
    }

public:
    static ChatPopup* create(EditorUI* ui) {
        auto ret = new ChatPopup();
        if (ret->init(ui)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

class $modify(DecoradorEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        if (auto menu = this->getChildByID("undo-menu")) {
            auto sprite = ButtonSprite::create("IA");
            sprite->setScale(0.6f);
            menu->addChild(CCMenuItemExt::createSpriteExtra(sprite, [this](auto*) {
                ChatPopup::create(this)->show();
            }));
            menu->updateLayout();
        }
        return true;
    }
};
