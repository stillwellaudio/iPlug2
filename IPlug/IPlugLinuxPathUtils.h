/*
 ==============================================================================

 This file is part of the iPlug 2 library. Copyright (C) the iPlug 2 developers.

 See LICENSE.txt for more info.

 ==============================================================================
*/

#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace iplug {
namespace linux_paths {

inline std::string RemoveTrailingSeparators(std::string path)
{
  while (path.size() > 1 && path.back() == '/')
    path.pop_back();

  return path;
}

inline std::string VST3ResourcePathFromModule(const std::filesystem::path& modulePath)
{
  const auto architectureDirectory = modulePath.parent_path();
  const auto architectureName = architectureDirectory.filename().string();
  constexpr std::string_view linuxSuffix = "-linux";

  if (architectureName.size() <= linuxSuffix.size()
      || architectureName.compare(
        architectureName.size() - linuxSuffix.size(), linuxSuffix.size(), linuxSuffix) != 0)
    return {};

  const auto contentsDirectory = architectureDirectory.parent_path();
  if (contentsDirectory.filename() != "Contents")
    return {};

  const auto bundleDirectory = contentsDirectory.parent_path();
  if (bundleDirectory.extension() != ".vst3")
    return {};

  auto result = (contentsDirectory / "Resources").lexically_normal().string();
  result.push_back('/');
  return result;
}

inline std::string CLAPResourcePathFromModule(const std::filesystem::path& modulePath)
{
  if (modulePath.extension() != ".clap")
    return {};

  auto result = modulePath.parent_path()
    / (modulePath.stem().string() + ".resources");
  auto resourcePath = result.lexically_normal().string();
  resourcePath.push_back('/');
  return resourcePath;
}

inline std::string PluginResourcePathFromModule(const std::filesystem::path& modulePath)
{
  auto resourcePath = VST3ResourcePathFromModule(modulePath);
  if (!resourcePath.empty())
    return resourcePath;

  return CLAPResourcePathFromModule(modulePath);
}

inline bool HasDotDotComponent(std::string_view path)
{
  size_t pos = 0;
  while (pos < path.size())
  {
    const size_t slash = path.find('/', pos);
    const size_t end = (slash == std::string_view::npos) ? path.size() : slash;
    if (end - pos == 2 && path[pos] == '.' && path[pos + 1] == '.')
      return true;
    if (slash == std::string_view::npos)
      break;
    pos = slash + 1;
  }
  return false;
}

inline bool IsSafeAbsoluteDir(const char* dir)
{
  return dir && dir[0] == '/' && !HasDotDotComponent(dir);
}

inline std::string ResolveXDGPath(
  const char* configuredPath, const char* homePath, const char* fallbackRelativePath)
{
  if (IsSafeAbsoluteDir(configuredPath))
    return RemoveTrailingSeparators(configuredPath);

  if (!IsSafeAbsoluteDir(homePath) || !fallbackRelativePath || !fallbackRelativePath[0]
      || HasDotDotComponent(fallbackRelativePath))
    return {};

  return (std::filesystem::path(homePath) / fallbackRelativePath).lexically_normal().string();
}

inline std::string FindResource(
  const std::filesystem::path& resourceDirectory, const std::filesystem::path& relativeName)
{
  if (relativeName.empty() || relativeName.is_absolute())
    return {};

  const auto normalizedName = relativeName.lexically_normal();
  for (const auto& component : normalizedName)
  {
    if (component == "..")
      return {};
  }

  const auto candidate = (resourceDirectory / normalizedName).lexically_normal();
  std::error_code error;
  if (!std::filesystem::is_regular_file(candidate, error) || error)
    return {};

  return candidate.string();
}

} // namespace linux_paths
} // namespace iplug
