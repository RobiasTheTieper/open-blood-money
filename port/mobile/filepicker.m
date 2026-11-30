#import "mobile/filepicker.h"
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

@interface OBGameFilePicker : NSObject <UIDocumentPickerDelegate>
@property(nonatomic, assign) SDL_DialogFileCallback callback;
@end

static OBGameFilePicker *s_picker;

@implementation OBGameFilePicker

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSURL *file = urls.firstObject;
    if (!file) {
        self.callback(NULL, NULL, -1);
        s_picker = nil;
        return;
    }
    NSFileManager *files = NSFileManager.defaultManager;
    NSURL *documents = [files URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    NSString *uuid = NSUUID.UUID.UUIDString;
    NSString *name = file.lastPathComponent;
    NSURL *imports = [documents URLByAppendingPathComponent:@"Imports" isDirectory:YES];
    NSURL *directory = [imports URLByAppendingPathComponent:uuid isDirectory:YES];
    NSURL *destination = [directory URLByAppendingPathComponent:name isDirectory:NO];
    NSError *error = nil;
    if ([files createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:&error] &&
        [files moveItemAtURL:file
                       toURL:destination
                       error:&error]) {
        NSString *relative = [NSString stringWithFormat:@"Imports/%@/%@", uuid, name];
        const char *paths[] = { relative.fileSystemRepresentation, NULL };
        self.callback(NULL, paths, 0);
    } else {
        [files removeItemAtURL:directory error:nil];
        SDL_Log("file import: %s", error.localizedDescription.UTF8String ?: "unknown error");
        self.callback(NULL, NULL, -1);
    }
    s_picker = nil;
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller
{
    const char *paths[] = { NULL };
    self.callback(NULL, paths, -1);
    s_picker = nil;
}

@end

void ShowIosGameFile(SDL_Window *pWindow, SDL_DialogFileCallback pCallback)
{
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(pWindow), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIViewController *presenter = window.rootViewController;
    if (!presenter) {
        pCallback(NULL, NULL, -1);
        return;
    }
    UIDocumentPickerViewController *dialog = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeZIP ] asCopy:YES];
    s_picker = [[OBGameFilePicker alloc] init];
    s_picker.callback = pCallback;
    dialog.delegate = s_picker;
    [presenter presentViewController:dialog animated:YES completion:nil];
}
