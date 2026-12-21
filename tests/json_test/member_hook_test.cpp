// Write contexts with a skip_member<T, I>(member) hook: glaze calls it before
// member I of T is written. Its result converts to bool (true leaves the
// member out) and stays alive until the member's value is written, so it can
// keep state for the member's subtree.

#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "glaze/glaze.hpp"
#include "ut/ut.hpp"

using namespace ut;

// hook_inner is written through pure reflection, hook_outer through glz::meta,
// so both object writer paths call the hook.
struct hook_inner
{
   int a{};
   int b{};
};

struct hook_outer
{
   int a{};
   hook_inner inner{};
   int c{};
};

template <>
struct glz::meta<hook_outer>
{
   using T = hook_outer;
   static constexpr auto value = object("a", &T::a, "inner", &T::inner, "c", &T::c);
};

// Runtime data in the context: keys to leave out (decided per request, not at
// compile time) and the current nesting level, which skip_member raises for
// the member's subtree and the returned skip object restores afterwards.
// Every member that is written records "<key>@<level>".
struct key_filter_context : glz::context
{
   template <class T, size_t I>
   auto skip_member(const auto&)
   {
      struct skip
      {
         key_filter_context& ctx;
         bool value;
         explicit operator bool() const { return value; }
         ~skip() { --ctx.level; }
      };
      constexpr auto key = glz::reflect<T>::keys[I];
      const bool is_skipped = skip_keys.contains(key);
      if (!is_skipped) {
         seen.push_back(std::string(key) + "@" + std::to_string(level));
      }
      ++level;
      return skip{*this, is_skipped};
   }

   std::set<std::string_view> skip_keys{};
   std::vector<std::string> seen{};
   int level{};
};

suite member_hook_tests = [] {
   const hook_outer value{.a = 1, .inner = {.a = 2, .b = 3}, .c = 4};

   // A plain context has no hook: every member is written.
   "no_hook"_test = [&] {
      std::string buffer{};
      expect(not glz::write_json(value, buffer));
      expect(buffer == R"({"a":1,"inner":{"a":2,"b":3},"c":4})") << buffer;
   };

   // Nothing to leave out: same output as without the hook; the recorded
   // levels show the skip object of "inner" is alive while its members are
   // written (level 1) and gone afterwards ("c" is back at level 0).
   "hook_writes_all"_test = [&] {
      key_filter_context ctx{};
      std::string buffer{};
      expect(not glz::write<glz::opts{}>(value, buffer, ctx));
      expect(buffer == R"({"a":1,"inner":{"a":2,"b":3},"c":4})") << buffer;
      expect(ctx.seen == std::vector<std::string>{"a@0", "inner@0", "a@1", "b@1", "c@0"});
      expect(ctx.level == 0);
   };

   // Runtime data decides: "b" (inside inner) and "c" are left out, commas
   // stay correct around the skipped members.
   "hook_skips_runtime_keys"_test = [&] {
      key_filter_context ctx{};
      ctx.skip_keys = {"b", "c"};
      std::string buffer{};
      expect(not glz::write<glz::opts{}>(value, buffer, ctx));
      expect(buffer == R"({"a":1,"inner":{"a":2}})") << buffer;
      expect(ctx.level == 0);
   };

   // Leaving out the first member: no leading comma before the next one.
   "hook_skips_first_member"_test = [&] {
      key_filter_context ctx{};
      ctx.skip_keys = {"a"};
      std::string buffer{};
      expect(not glz::write<glz::opts{}>(value, buffer, ctx));
      expect(buffer == R"({"inner":{"b":3},"c":4})") << buffer;
   };
};

int main() { return 0; }
