# Hibikase

Hibikase is a karaoke lyrics editor. It focuses on a workflow of accurately timing each syllable.

## Download

If you just want to download and run Hibikase, please visit: https://github.com/mooncatkaraoke/hibikase/releases

## Supported formats

Read and write:

* Soramimi Karaoke (.txt)

Import only:

* VOCALOID3 (.vsqx)
* VOCALOID4 (.vsqx)
* Synthesizer V (.svp)

Hibikase only deals with timing, so pitch information isn't preserved when importing from a format that supports pitch.

## Requirements

Hibikase can use either Qt 5 or Qt 6 as its GUI toolkit.

The officially supported operating systems are Windows, macOS and Linux. Other operating systems haven't been tested. For information on which versions of Windows, macOS and Linux are supported, please check the version requirements for a specific Qt release.

## Build

The below instructions describe how to build Hibikase using Qt Creator. You can also build it in other ways using qmake.

1. Install git.
2. Clone hibikase using git. (Please actually use git, otherwise Hibikase will fail to figure out what version number it should have.)
3. In the hibikase directory, run `git submodule update --init` to download the dr_libs and rubberband submodules.
4. Install Qt Creator.
5. Make sure you have a version of Qt installed. If you're using Windows, this is normally done through the Qt Creator online installer. On Windows, you must use an MSVC version of Qt, not a MinGW version. If you're using Linux, you will likely want to download Qt development packages using your package manager. Regardless of which operating system you're using, you need the Qt modules Core, Widgets, and Multimedia. Core and Widgets are standard, but Multimedia may be a separate download.
6. Open build.pro using Qt Creator.
7. If you're using Windows, make sure you have Visual Studio installed, and make sure you configure an MSVC kit for the Qt Creator project. A MinGW kit will not work. (Click on Projects in the toolbar on the left side of the window to see the currently configured kit.)
8. Press the green Run button in Qt Creator.

## Contributing

Hibikase is developed without generative AI. If you want to contribute, don't use generative AI in any way when making your contribution.

Hibikase is a small project, and we may not take in all contributions. If there's a feature you're interested in adding, it's best to ask if there's interest in the feature before implementing the feature.

## License

Hibikase is available under version 2 of the GNU General Public License, or at your choice, any later version. Some source code files are also available under additional licenses. See each source code file for details.
