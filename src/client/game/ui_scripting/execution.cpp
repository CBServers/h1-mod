#include <std_include.hpp>
#include "execution.hpp"
#include "component/ui_scripting.hpp"
#include "component/console.hpp"

#include <utils/string.hpp>

namespace ui_scripting
{
	namespace
	{
		script_value get_field(void* ptr, game::hks::HksObjectType type, const script_value& key)
		{
			const auto state = *game::hks::lua_state;
			const auto top = state->m_apistack.top;

			push_value(key);

			game::hks::HksObject value{};
			game::hks::HksObject obj{};
			obj.t = type;
			obj.v.ptr = ptr;

			game::hks::hks_obj_gettable(&value, state, &obj, &state->m_apistack.top[-1]);
			state->m_apistack.top = top;
			return value;
		}

		void set_field(void* ptr, game::hks::HksObjectType type, const script_value& key, const script_value& value)
		{
			const auto state = *game::hks::lua_state;

			game::hks::HksObject obj{};
			obj.t = type;
			obj.v.ptr = ptr;

			game::hks::hks_obj_settable(state, &obj, &key.get_raw(), &value.get_raw());
		}

		constexpr auto TITLE_MENU = "mp_main_menu";
		constexpr auto PLAY_ONLINE_BUTTON = "mp_main_menu_play_online";
		constexpr auto WAITING_FOR_ONLINE = 1; // WaitingForNetworkType.Online

		script_value get_member(const script_value& object, const std::string& key)
		{
			return object.is<table>() ? object.as<table>().get(key) : object.as<userdata>().get(key);
		}

		// Through the game's own pcall, so a Lua error comes back as an exception.
		script_value protected_call(const table& globals, const script_value& function, const arguments& args)
		{
			arguments call_args{function};
			call_args.insert(call_args.end(), args.begin(), args.end());

			const auto results = globals.get("pcall")(call_args);
			const auto result = results.size() > 1 ? results[1] : script_value{};
			if (!results[0].as<bool>())
			{
				throw std::runtime_error(result.is<std::string>() ? result.as<std::string>() : "unknown error");
			}

			return result;
		}

		script_value get_lui_root(const table& globals)
		{
			return protected_call(globals, get_member(globals.get("Engine"), "GetLuiRoot"), {});
		}
	}

	void push_value(const script_value& value)
	{
		const auto state = *game::hks::lua_state;
		*state->m_apistack.top = value.get_raw();
		state->m_apistack.top++;
	}

	void push_value(const game::hks::HksObject& value)
	{
		const auto state = *game::hks::lua_state;
		*state->m_apistack.top = value;
		state->m_apistack.top++;
	}

	script_value get_return_value(int offset)
	{
		const auto state = *game::hks::lua_state;
		return state->m_apistack.top[-1 - offset];
	}

	arguments get_return_values()
	{
		const auto state = *game::hks::lua_state;
		const auto count = static_cast<int>(state->m_apistack.top - state->m_apistack.base);
		arguments values;

		for (auto i = count - 1; i >= 0; i--)
		{
			const auto v = get_return_value(i);
			values.push_back(v);
		}

		if (values.empty())
		{
			values.push_back({});
		}

		return values;
	}

	arguments get_return_values(game::hks::HksObject* base)
	{
		const auto state = *game::hks::lua_state;
		const auto count = static_cast<int>(state->m_apistack.top - base);
		arguments values;

		for (auto i = count - 1; i >= 0; i--)
		{
			const auto v = get_return_value(i);
			values.push_back(v);
		}

		if (values.empty())
		{
			values.push_back({});
		}

		return values;
	}

	bool notify(const std::string& name, const event_arguments& arguments)
	{
		const auto state = *game::hks::lua_state;
		if (state == nullptr)
		{
			return false;
		}

		const auto _1 = gsl::finally(game::LUI_LeaveCriticalSection);
		game::LUI_EnterCriticalSection();

		try
		{
			const auto engine = get_globals().get("Engine").as<table>();
			const auto root = engine.get("GetLuiRoot")()[0].as<userdata>();
			const auto process_event = root.get("processEvent");

			table event{};
			event.set("name", name);
			event.set("dispatchChildren", true);

			for (const auto& arg : arguments)
			{
				event.set(arg.first, arg.second);
			}

			process_event(root, event);
			return true;
		}
		catch (const std::exception& e)
		{
			console::error("Error processing event '%s' %s\n", name.data(), e.what());
		}

		return false;
	}

	title_menu get_title_menu()
	{
		if (*game::hks::lua_state == nullptr || !game::Menu_IsMenuOpenAndVisible(0, TITLE_MENU))
		{
			return title_menu::closed;
		}

		const auto _0 = gsl::finally(game::LUI_LeaveCriticalSection);
		game::LUI_EnterCriticalSection();

		try
		{
			const auto globals = table((*::game::hks::lua_state)->globals.v.table);
			if (protected_call(globals, globals.get("GetWaitingForNetworkType"), {}).as<int>() == WAITING_FOR_ONLINE)
			{
				return title_menu::signing_in;
			}

			const auto flow_manager = get_member(globals.get("LUI"), "FlowManager");
			const auto topmost = protected_call(globals, get_member(flow_manager, "IsMenuTopmost"),
				{get_lui_root(globals), TITLE_MENU});
			return topmost.as<bool>() ? title_menu::idle : title_menu::covered;
		}
		catch (const std::exception& e)
		{
			console::error("Error reading the title menu: %s\n", e.what());
		}

		return title_menu::covered;
	}

	// The same event the game sends the button itself once the online data arrived.
	bool press_play_online()
	{
		if (*game::hks::lua_state == nullptr)
		{
			return false;
		}

		const auto _0 = gsl::finally(game::LUI_LeaveCriticalSection);
		game::LUI_EnterCriticalSection();

		try
		{
			const auto globals = table((*::game::hks::lua_state)->globals.v.table);
			const auto root = get_lui_root(globals);
			const auto button = protected_call(globals, get_member(root, "getFirstDescendentById"), {root, PLAY_ONLINE_BUTTON});

			table event{};
			event.set("name", "button_action");
			event.set("controller", 0);
			event.set("noRefocus", true);

			protected_call(globals, get_member(button, "processEvent"), {button, event});
			return true;
		}
		catch (const std::exception& e)
		{
			console::error("Error pressing Play Online: %s\n", e.what());
		}

		return false;
	}

	arguments call_script_function(const function& function, const arguments& arguments)
	{
		const auto state = *game::hks::lua_state;
		const auto top = state->m_apistack.top;

		push_value(function);
		for (auto i = arguments.begin(); i != arguments.end(); ++i)
		{
			push_value(*i);
		}

		game::hks::vm_call_internal(state, static_cast<int>(arguments.size()), -1, 0);
		const auto args = get_return_values(top);
		state->m_apistack.top = top;
		return args;
	}

	script_value get_field(const userdata& self, const script_value& key)
	{
		return get_field(self.ptr, game::hks::TUSERDATA, key);
	}

	script_value get_field(const table& self, const script_value& key)
	{
		return get_field(self.ptr, game::hks::TTABLE, key);
	}

	void set_field(const userdata& self, const script_value& key, const script_value& value)
	{
		set_field(self.ptr, game::hks::TUSERDATA, key, value);
	}

	void set_field(const table& self, const script_value& key, const script_value& value)
	{
		set_field(self.ptr, game::hks::TTABLE, key, value);
	}
}
