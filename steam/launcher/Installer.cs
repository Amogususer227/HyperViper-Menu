// SPDX-License-Identifier: GPL-3.0-or-later
// Finds the game and puts HyperViper in it. It only ever writes or deletes HyperViper's own files.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text.RegularExpressions;

namespace HyperViper.Steam
{
    public sealed class Installer
    {
        public const string AppId = "1533390", Exe = "Gorilla Tag.exe";
        readonly byte[] menu;
        public string Game { get; private set; }
        public Installer(byte[] menu) { this.menu = menu; }

        public static bool IsGame(string folder)
        {
            try { return !string.IsNullOrEmpty(folder) && File.Exists(Path.Combine(folder, Exe)) && Directory.Exists(Path.Combine(folder, "Gorilla Tag_Data")); }
            catch (ArgumentException) { return false; }
        }
        // `chosen` is the folder someone picked before. Otherwise it looks through every Steam library.
        public bool Find(IEnumerable<string> steamFolders, string chosen)
        {
            Game = IsGame(chosen) ? Path.GetFullPath(chosen) : steamFolders.SelectMany(Libraries).Select(InLibrary).FirstOrDefault(IsGame);
            return Game != null;
        }
        static IEnumerable<string> Libraries(string steam)
        {
            if (string.IsNullOrEmpty(steam)) yield break;
            yield return steam;
            string list = Path.Combine(steam, "steamapps", "libraryfolders.vdf"), text;
            try { text = File.ReadAllText(list); } catch (IOException) { yield break; } catch (UnauthorizedAccessException) { yield break; }
            foreach (Match m in Regex.Matches(text, "\"path\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\"")) yield return m.Groups[1].Value.Replace("\\\\", "\\");
        }
        static string InLibrary(string library)
        {
            try
            {
                string text = File.ReadAllText(Path.Combine(library, "steamapps", "appmanifest_" + AppId + ".acf"));
                var m = Regex.Match(text, "\"installdir\"\\s+\"([^\"/\\\\:]+)\"");
                return m.Success && m.Groups[1].Value != ".." ? Path.Combine(library, "steamapps", "common", m.Groups[1].Value) : null;
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException || e is ArgumentException || e is NotSupportedException) { return null; }
        }

        public bool HasBepInEx => Game != null && File.Exists(Path.Combine(Game, "BepInEx", "core", "BepInEx.dll")) && File.Exists(Path.Combine(Game, "winhttp.dll"));
        public string Target => Path.Combine(Game, "BepInEx", "plugins", "HyperViper", "HyperViper.dll");
        public bool Installed => Game != null && File.Exists(Target);
        public bool UpToDate
        {
            get
            {
                try { return Installed && Hash(File.ReadAllBytes(Target)) == Hash(menu); } catch (IOException) { return false; }
            }
        }
        static string Hash(byte[] b) { using (var s = SHA256.Create()) return BitConverter.ToString(s.ComputeHash(b)); }

        // First next to it and then in its place, so there is never half a file
        public void Install()
        {
            if (!HasBepInEx) throw new InvalidOperationException("BepInEx isn't installed in the game yet.");
            Directory.CreateDirectory(Path.GetDirectoryName(Target));
            string part = Target + ".new";
            File.WriteAllBytes(part, menu);
            if (File.Exists(Target)) File.Replace(part, Target, null); else File.Move(part, Target);
        }
        public void Remove()
        {
            if (!Installed) return;
            File.Delete(Target);
            string folder = Path.GetDirectoryName(Target);
            if (!Directory.EnumerateFileSystemEntries(folder).Any()) Directory.Delete(folder);
        }
    }
}
