#include <std_include.hpp>
#include "game/game.hpp"

#include "localization.hpp"

#include <utils/io.hpp>
#include <utils/string.hpp>

#define LOCALIZATION_FILE "localization.txt"

namespace localization
{
	namespace
	{
		std::string read_language_file()
		{
			std::string data;
			if (!utils::io::read_file(LOCALIZATION_FILE, &data))
			{
				return {};
			}

			if (data.starts_with("\xEF\xBB\xBF"))
			{
				data.erase(0, 3);
			}

			auto line = data.substr(0, data.find_first_of("\r\n"));
			line.erase(line.find_last_not_of(" \t") + 1);
			line.erase(0, line.find_first_not_of(" \t"));
			return line;
		}

		std::optional<std::string> resolve_language(const std::string& name)
		{
			int index{};
			if (name.empty() || !game::SEH_GetLanguageIndexForName(name.data(), &index))
			{
				return {};
			}

			return game::SEH_GetLanguageName(index);
		}
	}

	std::optional<std::string> get_language_name()
	{
		static const auto name = resolve_language(read_language_file());
		return name;
	}
}
