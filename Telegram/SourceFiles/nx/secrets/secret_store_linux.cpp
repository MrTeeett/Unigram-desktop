#include "nx/secrets/secret_store.h"

namespace Nx::Secrets {

bool IsAvailable() noexcept {
	return false;
}

ReadResult Read(Slot) {
	return { .status = Status::Unavailable };
}

Status Write(Slot, Value) {
	return Status::Unavailable;
}

Status Remove(Slot) {
	return Status::Unavailable;
}

Status Contains(Slot) {
	return Status::Unavailable;
}

} // namespace Nx::Secrets
